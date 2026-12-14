#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace xc {

namespace core {
template <typename T>
struct Result;
template <>
struct Result<void>;
}  // namespace core

namespace probe {
class IFfprobeRunner;
}
namespace repair {
class IFfmpegRepairer;
}
namespace player {
class IMpvPlayer;
}

namespace app {

struct AppConfig;

struct PlaybackCallbacks {
    std::function<void(const std::string&)> onStatus;
    std::function<void(double)> onPosition;
    std::function<void(double)> onDuration;
    std::function<void()> onPlaybackEnded;
    // 实际喂给播放内核的媒体源：DAV 场景是重封装后的 MKV 代理，缓存命中是代理文件。
    // 空字符串表示当前媒体无需视频解码（纯音频）。软件渲染后端据此启动解码器。
    // 第二个参数是起播位置（秒）：代理切换时继承原文件的播放进度，避免从 0 重解。
    // 注意：可能来自工作线程（DAV 转换线程 / 后台修复线程），UI 侧只能入信箱。
    std::function<void(const std::string&, double)> onVideoSource;
};

class PlaybackController {
public:
    PlaybackController(const AppConfig& cfg,
                       std::unique_ptr<xc::probe::IFfprobeRunner> probe,
                       std::unique_ptr<xc::repair::IFfmpegRepairer> repairer,
                       std::unique_ptr<xc::player::IMpvPlayer> player);
    ~PlaybackController();

    void setCallbacks(PlaybackCallbacks cb);
    // 绑定嵌入渲染窗口句柄并初始化播放内核（既有签名不变，补充必要入口）。
    xc::core::Result<void> attachVideoWindow(void* handle);
    xc::core::Result<void> openFile(const std::string& path);
    // 音频轻量入口：纯音频无需索引/时间戳修复，跳过探测与后台代理，直接播放。
    xc::core::Result<void> openAudioFile(const std::string& path);
    void setPlaylist(const std::vector<std::string>& paths);
    void next();
    void prev();
    void play();
    void pause();
    void stop();
    void seek(double sec);
    // 当前播放位置（秒），供相对快进/快退计算。
    double positionSec() const;
    // 当前媒体总时长（秒）。供 UI 线程主动轮询刷新控制条，
    // 避免跨线程回调在某些 Qt/内核组合下不刷新时长时间显示 00:00。
    double durationSec() const;
    void setVolume(int vol);
    // 播放倍速（1.0 为正常速度）。
    void setSpeed(double speed);

    // ---- 软件渲染后端所需的只读参数（0.5.0）----
    // 随包 ffmpeg 路径（AppConfig::ffmpegPath，可被 XC_FFMPEG 覆盖）。
    std::string ffmpegPath() const;
    // 当前视频帧尺寸；内核未就绪时为 0（调用方需容忍并稍后重试）。
    int videoWidth() const;
    int videoHeight() const;
    // 当前媒体标称帧率；取不到返回 0（调用方兜底 25）。
    double containerFps() const;
    // 当前媒体是否含音轨：决定软件渲染用内核时钟还是墙钟。
    bool currentHasAudio() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace app
}  // namespace xc
