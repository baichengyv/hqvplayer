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
    double positionSec() const override;
    double durationSec() const override;
    void setEndCallback(std::function<void()> cb) override;
    void setErrorCallback(std::function<void(std::string)> cb) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace xc::player
