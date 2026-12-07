#include "xinchuang/player/MpvPlayer.hpp"

#include <atomic>
#include <cstdint>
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
                std::lock_guard<std::mutex> lock(callbackMutex);
                if (endCallback) {
                    endCallback();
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
    impl_->handle = mpv_create();
    if (impl_->handle == nullptr) {
        return xc::core::Result<void>::fail(xc::core::ResultCode::Failed,
                                            "无法创建 mpv 实例");
    }
    mpv_set_option_string(impl_->handle, "input-default-bindings", "yes");
    mpv_set_option_string(impl_->handle, "osc", "yes");
    mpv_set_option_string(impl_->handle, "force-window", "no");
    if (mpv_initialize(impl_->handle) < 0) {
        std::cerr << kLogPrefix << " mpv 初始化失败" << std::endl;
        mpv_terminate_destroy(impl_->handle);
        impl_->handle = nullptr;
        return xc::core::Result<void>::fail(xc::core::ResultCode::Failed,
                                            "mpv 初始化失败");
    }
    // mpv 1.107 的 mpv_set_property 第 4 参数为 void*，需非常量左值。
    std::int64_t windowId = reinterpret_cast<std::int64_t>(embedWindowId);
    mpv_set_property(impl_->handle, "wid", MPV_FORMAT_INT64, &windowId);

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
