#include "xinchuang/player/MpvPlayer.hpp"

#include <atomic>
#include <clocale>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

extern "C" {
#include <mpv/client.h>
}

namespace xc::player {
namespace {

const char* kLogPrefix = "[player]";

// 视频后端选择：
//   默认 software —— mpv 只做音频 + 时钟，画面交给 Qt 光栅绘制；
//   设为 mpv      —— 走旧的 mpv vo 路径（仅用于对比排查 / 有 GL 的机器）。
// 背景：麒麟 kare 兼容容器内没有可用 GL/EGL，包内 libmpv 只编进了 opengl 一种
// vo，mpv 初始化 EGL 时会把 X 连接打断（XIO fatal），进程直接退出。
bool softwareVideoBackendEnabled() {
    const char* mode = std::getenv("HQV_VIDEO_BACKEND");
    if (mode == nullptr || mode[0] == '\0') {
        return true;
    }
    if (std::strcmp(mode, "mpv") == 0) {
        return false;
    }
    return true;
}

void setString(mpv_handle* handle, const char* key, const std::string& value) {
    if (handle != nullptr && !value.empty()) {
        mpv_set_property_string(handle, key, value.c_str());
    }
}

void applyPreset(mpv_handle* handle, const xc::core::MpvPreset& preset,
                 const std::string& hwdecPolicy) {
    setString(handle, "demuxer", preset.demuxer);
    setString(handle, "format", preset.format);
    setString(handle, "demuxer-lavf-fflags", preset.fflags);
    setString(handle, "hwdec", hwdecPolicy.empty() ? "auto-safe" : hwdecPolicy);
    setString(handle, "video-sync",
              preset.syncMode == "lenient" ? "display-resample" : "audio");
    if (preset.masterClock == "no-audio") {
        setString(handle, "audio", "no");
    }
    if (preset.framerate > 0) {
        setString(handle, "demuxer-rawvid-framerate",
                  std::to_string(preset.framerate));
    }
    for (const auto& option : preset.extraOptions) {
        setString(handle, option.first.c_str(), option.second);
    }
}

}  // namespace

struct MpvPlayer::Impl {
    mpv_handle* handle{nullptr};
    std::thread eventThread;
    std::atomic<bool> running{false};
    // 软件渲染后端：mpv 不创建任何视频输出（vo=null），也不嵌入原生窗口。
    bool softwareBackend{true};
    std::function<void()> endCallback;
    std::function<void(std::string)> errorCallback;
    mutable std::mutex callbackMutex;

    void runEventLoop() {
        while (running.load()) {
            mpv_event* event = mpv_wait_event(handle, 0.1);
            if (event == nullptr) {
                continue;
            }
            if (event->event_id == MPV_EVENT_SHUTDOWN) {
                break;
            }
            if (event->event_id == MPV_EVENT_END_FILE) {
                // 只有"播到结尾"才算播放结束。loadfile replace（后台代理切换）、
                // stop、shutdown 同样会发 END_FILE，若一并当成结束，UI 会提前
                // 进入"播放结束"并把软件渲染置为暂停（表现为画面卡住/黑屏）。
                const auto* endFile =
                    static_cast<const mpv_event_end_file*>(event->data);
                const bool reachedEndOfFile =
                    endFile == nullptr ||
                    endFile->reason == MPV_END_FILE_REASON_EOF;
                if (reachedEndOfFile) {
                    // reason/error 一并输出：软件渲染下 mpv 只播音频与时钟，
                    // 若出现非 0 的 reason 值，可据此区分"真播完"与异常中断。
                    std::cerr << kLogPrefix << " mpv 播放结束（reason="
                              << (endFile == nullptr ? -1 : endFile->reason)
                              << " error=" << event->error << "）"
                              << std::endl;
                    std::lock_guard<std::mutex> lock(callbackMutex);
                    if (endCallback) {
                        endCallback();
                    }
                }
            }
            // libmpv 1.107+ 移除了 MPV_EVENT_ERROR 枚举；错误统一通过
            // event.error（mpv_error，负值表示失败）报告，见 client.h mpv_event。
            if (event->error < 0) {
                std::lock_guard<std::mutex> lock(callbackMutex);
                if (errorCallback) {
                    errorCallback(std::string("mpv 事件错误（") +
                                  std::to_string(event->error) + "）");
                }
            }
        }
    }
};

MpvPlayer::MpvPlayer() : impl_(new Impl()) {}

MpvPlayer::~MpvPlayer() {
    impl_->running.store(false);
    if (impl_->eventThread.joinable()) {
        impl_->eventThread.join();
    }
    if (impl_->handle != nullptr) {
        mpv_terminate_destroy(impl_->handle);
        impl_->handle = nullptr;
    }
}

xc::core::Result<void> MpvPlayer::initialize(void* embedWindowId) {
    if (embedWindowId == nullptr) {
        return xc::core::Result<void>::fail(xc::core::ResultCode::InvalidArgument,
                                            "渲染窗口句柄为空");
    }
    if (impl_->handle != nullptr) {
        return xc::core::Result<void>::ok();
    }
    // libmpv 0.27（client API 1.25）在 LC_NUMERIC 不是 "C" 时会让 mpv_create()
    // 直接返回 NULL（只打印一条 Non-C locale 警告）。QApplication 构造时会把
    // LC_ALL 重置为桌面 locale，因此 main() 里那次 setlocale 会被覆盖；这里在
    // 创建实例前重新固定一次，保证播放内核一定能创建成功。
    std::setlocale(LC_NUMERIC, "C");
    impl_->handle = mpv_create();
    if (impl_->handle == nullptr) {
        return xc::core::Result<void>::fail(xc::core::ResultCode::Failed,
                                            "无法创建 mpv 实例");
    }
    // 关闭 mpv 自带 OSC 与默认输入绑定：OSC 会在画面底部再画一套控制条，
    // 与 Qt 的 PlayerControlBar 叠成两条；默认绑定（左键 cycle pause 等）
    // 会抢占点击，导致 Qt 控制条点了没反应。控制全部交给 Qt。
    mpv_set_option_string(impl_->handle, "input-default-bindings", "no");
    mpv_set_option_string(impl_->handle, "osc", "no");
    mpv_set_option_string(impl_->handle, "force-window", "no");

    // ---- 软件渲染后端（默认）----
    // 硬约束：容器内没有任何可用 GL/EGL，而包内 libmpv 只编进了 opengl 一种 vo。
    // 只要让 mpv 出画，它就会尝试创建 EGL/DRI 屏幕并打断 X 连接（XIO fatal），
    // 进程 2 秒内退出。因此这里彻底关闭 mpv 的视频输出：vo=null 是纯丢弃型
    // 输出（不碰 GL/X），配合 vid=no 只解音频；画面由 Qt 光栅绘制。
    impl_->softwareBackend = softwareVideoBackendEnabled();
    if (impl_->softwareBackend) {
        mpv_set_option_string(impl_->handle, "vo", "null");
        mpv_set_option_string(impl_->handle, "hwdec", "no");
        // 封面图会被当成视频轨；软件后端下无需它，避免 mpv 走视频链路。
        mpv_set_option_string(impl_->handle, "audio-display", "no");
        mpv_set_option_string(impl_->handle, "video-sync", "audio");
        mpv_set_option_string(impl_->handle, "keep-open", "no");
        // 默认只解音频（vid=no）；play() 会按媒体是否含音轨再精调一次。
        mpv_set_option_string(impl_->handle, "vid", "no");
    }

    if (mpv_initialize(impl_->handle) < 0) {
        std::cerr << kLogPrefix << " mpv 初始化失败" << std::endl;
        mpv_terminate_destroy(impl_->handle);
        impl_->handle = nullptr;
        return xc::core::Result<void>::fail(xc::core::ResultCode::Failed,
                                            "mpv 初始化失败");
    }
    if (impl_->softwareBackend) {
        // 软件后端不嵌入任何原生窗口：mpv 侧没有视频输出，不需要 wid。
        std::cout << kLogPrefix << " 视频后端：software（mpv vo=null，画面由 Qt 光栅绘制）"
                  << std::endl;
    } else {
        // mpv 1.107 的 mpv_set_property 第 4 参数为 void*，需非常量左值。
        std::int64_t windowId = reinterpret_cast<std::int64_t>(embedWindowId);
        mpv_set_property(impl_->handle, "wid", MPV_FORMAT_INT64, &windowId);
        std::cout << kLogPrefix << " 视频后端：mpv（vo=opengl，需可用 GL）"
                  << std::endl;
    }

    impl_->running.store(true);
    impl_->eventThread = std::thread([this]() { impl_->runEventLoop(); });
    return xc::core::Result<void>::ok();
}

xc::core::Result<void> MpvPlayer::play(const PlayOptions& opts) {
    if (impl_->handle == nullptr) {
        return xc::core::Result<void>::fail(xc::core::ResultCode::InvalidArgument,
                                            "播放器未初始化");
    }
    if (opts.path.empty()) {
        return xc::core::Result<void>::fail(xc::core::ResultCode::InvalidArgument,
                                            "播放路径为空");
    }
    applyPreset(impl_->handle, opts.preset, opts.hwdecPolicy);
    if (impl_->softwareBackend) {
        // 预设里的 hwdec / video-sync 是为 mpv 自己出画准备的（如
        // display-resample 需要显示输出）；软件后端一律覆盖为"不碰 GL"的取值。
        mpv_set_property_string(impl_->handle, "hwdec", "no");
        mpv_set_property_string(impl_->handle, "video-sync", "audio");
        if (opts.hasAudio) {
            // 有音轨：只解音频，视频交给随包 ffmpeg 解码（避免重复解码）。
            mpv_set_property_string(impl_->handle, "aid", "auto");
            mpv_set_property_string(impl_->handle, "vid", "no");
        } else {
            // 无音轨：必须保留 mpv 的视频解复用，由 vo=null 提供实时时钟；
            // 否则 mpv 没有任何输出会立刻 EOF，进度条/时长/结束判定全错。
            mpv_set_property_string(impl_->handle, "aid", "no");
            mpv_set_property_string(impl_->handle, "vid", "auto");
        }
    }
    const char* command[] = {"loadfile", opts.path.c_str(), "replace", nullptr};
    if (mpv_command(impl_->handle, command) < 0) {
        return xc::core::Result<void>::fail(xc::core::ResultCode::Failed,
                                            "加载文件失败");
    }
    mpv_set_property_string(impl_->handle, "pause", "no");
    return xc::core::Result<void>::ok();
}

void MpvPlayer::pause() {
    if (impl_->handle != nullptr) {
        mpv_set_property_string(impl_->handle, "pause", "yes");
    }
}

void MpvPlayer::resume() {
    if (impl_->handle != nullptr) {
        mpv_set_property_string(impl_->handle, "pause", "no");
    }
}

void MpvPlayer::stop() {
    if (impl_->handle != nullptr) {
        const char* command[] = {"stop", nullptr};
        mpv_command(impl_->handle, command);
    }
}

xc::core::Result<void> MpvPlayer::seek(double sec, bool absolute) {
    if (impl_->handle == nullptr) {
        return xc::core::Result<void>::fail(xc::core::ResultCode::InvalidArgument,
                                            "播放器未初始化");
    }
    const std::string position = std::to_string(sec);
    const char* mode = absolute ? "absolute" : "relative";
    const char* command[] = {"seek", position.c_str(), mode, nullptr};
    if (mpv_command(impl_->handle, command) < 0) {
        return xc::core::Result<void>::fail(xc::core::ResultCode::Failed,
                                            "跳转失败");
    }
    return xc::core::Result<void>::ok();
}

void MpvPlayer::setVolume(int vol) {
    if (impl_->handle == nullptr) {
        return;
    }
    const int clamped = vol < 0 ? 0 : (vol > 100 ? 100 : vol);
    std::int64_t value = clamped;
    mpv_set_property(impl_->handle, "volume", MPV_FORMAT_INT64, &value);
}

void MpvPlayer::setSpeed(double speed) {
    if (impl_->handle == nullptr) {
        return;
    }
    // mpv 1.107 的 mpv_set_property 第 4 参为 void*，需非常量左值。
    double value = speed < 0.0 ? 0.0 : speed;
    mpv_set_property(impl_->handle, "speed", MPV_FORMAT_DOUBLE, &value);
}

double MpvPlayer::containerFps() const {
    if (impl_->handle == nullptr) {
        return 0.0;
    }
    double value = 0.0;
    if (mpv_get_property(impl_->handle, "container-fps", MPV_FORMAT_DOUBLE,
                         &value) < 0) {
        return 0.0;
    }
    // mpv 在未加载 / 未就绪时会返回 0 或异常值，交由调用方兜底默认帧率。
    if (value <= 0.0 || value > 240.0) {
        return 0.0;
    }
    return value;
}

int MpvPlayer::videoWidth() const {
    if (impl_->handle == nullptr) {
        return 0;
    }
    std::int64_t value = 0;
    if (mpv_get_property(impl_->handle, "width", MPV_FORMAT_INT64, &value) < 0) {
        return 0;
    }
    return static_cast<int>(value);
}

int MpvPlayer::videoHeight() const {
    if (impl_->handle == nullptr) {
        return 0;
    }
    std::int64_t value = 0;
    if (mpv_get_property(impl_->handle, "height", MPV_FORMAT_INT64, &value) < 0) {
        return 0;
    }
    return static_cast<int>(value);
}

double MpvPlayer::positionSec() const {
    double value = 0.0;
    if (impl_->handle != nullptr) {
        mpv_get_property(impl_->handle, "time-pos", MPV_FORMAT_DOUBLE, &value);
    }
    return value;
}

double MpvPlayer::durationSec() const {
    double value = 0.0;
    if (impl_->handle != nullptr) {
        mpv_get_property(impl_->handle, "duration", MPV_FORMAT_DOUBLE, &value);
    }
    return value;
}

void MpvPlayer::setEndCallback(std::function<void()> cb) {
    std::lock_guard<std::mutex> lock(impl_->callbackMutex);
    impl_->endCallback = std::move(cb);
}

void MpvPlayer::setErrorCallback(std::function<void(std::string)> cb) {
    std::lock_guard<std::mutex> lock(impl_->callbackMutex);
    impl_->errorCallback = std::move(cb);
}

}  // namespace xc::player
