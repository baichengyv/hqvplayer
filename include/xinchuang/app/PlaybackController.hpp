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
    void setPlaylist(const std::vector<std::string>& paths);
    void next();
    void prev();
    void play();
    void pause();
    void stop();
    void seek(double sec);
    // 当前播放位置（秒），供相对快进/快退计算。
    double positionSec() const;
    void setVolume(int vol);
    // 播放倍速（1.0 为正常速度）。
    void setSpeed(double speed);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace app
}  // namespace xc
