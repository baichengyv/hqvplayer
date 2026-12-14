#pragma once

#include <functional>
#include <memory>
#include <string>

#include "xinchuang/core/ProfileRules.hpp"
#include "xinchuang/core/Types.hpp"

namespace xc::player {

struct PlayOptions {
    std::string path;
    xc::core::MpvPreset preset;
    std::string hwdecPolicy{"auto-safe"};
    // 媒体是否含音频流（软件渲染后端用来决定 mpv 侧解哪一路）：
    //   true  -> mpv 只解音频（vid=no），作为音频主时钟；
    //   false -> mpv 保留视频解复用（aid=no、vo=null）以提供实时时钟，
    //            否则 mpv 没有任何输出会立刻 EOF，进度与时长全错。
    // 未知时按 true 处理（保守方向）。
    bool hasAudio{true};
};

class IMpvPlayer {
public:
    virtual ~IMpvPlayer() = default;
    virtual xc::core::Result<void> initialize(void* embedWindowId) = 0;
    virtual xc::core::Result<void> play(const PlayOptions& opts) = 0;
    virtual void pause() = 0;
    virtual void resume() = 0;
    virtual void stop() = 0;
    virtual xc::core::Result<void> seek(double sec, bool absolute) = 0;
    virtual void setVolume(int vol) = 0;
    // 倍速控制。提供默认空实现以兼容不关心倍速的播放器桩（tests 禁止改动）。
    virtual void setSpeed(double speed) { (void)speed; }
    // 视频参数（软件渲染后端用）：取不到时返回 0，调用方需自备默认值。
    virtual double containerFps() const { return 0.0; }
    virtual int videoWidth() const { return 0; }
    virtual int videoHeight() const { return 0; }
    virtual double positionSec() const = 0;
    virtual double durationSec() const = 0;
    virtual void setEndCallback(std::function<void()> cb) = 0;
    virtual void setErrorCallback(std::function<void(std::string)> cb) = 0;
};

// libmpv 封装：唯一允许接触 mpv C API 的实现类，头文件不泄漏 mpv 类型。
class MpvPlayer : public IMpvPlayer {
public:
    MpvPlayer();
    ~MpvPlayer() override;
    xc::core::Result<void> initialize(void* embedWindowId) override;
    xc::core::Result<void> play(const PlayOptions& opts) override;
    void pause() override;
    void resume() override;
    void stop() override;
    xc::core::Result<void> seek(double sec, bool absolute) override;
    void setVolume(int vol) override;
    void setSpeed(double speed) override;
    double containerFps() const override;
    int videoWidth() const override;
    int videoHeight() const override;
    double positionSec() const override;
    double durationSec() const override;
    void setEndCallback(std::function<void()> cb) override;
    void setErrorCallback(std::function<void(std::string)> cb) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace xc::player
