#pragma once

#include <functional>
#include <string>
#include <vector>

#include "xinchuang/player/MpvPlayer.hpp"

namespace xc::player {

// 播放器桩：记录调用序列，供本机断言三级处置与代理切换分支。
class FakeMpvPlayer : public IMpvPlayer {
public:
    xc::core::Result<void> initialize(void* embedWindowId) override {
        calls.push_back("initialize");
        windowId_ = embedWindowId;
        return xc::core::Result<void>::ok();
    }

    xc::core::Result<void> play(const PlayOptions& opts) override {
        calls.push_back("play:" + opts.path);
        currentPath_ = opts.path;
        lastPreset_ = opts.preset;
        return xc::core::Result<void>::ok();
    }

    void pause() override { calls.push_back("pause"); }
    void resume() override { calls.push_back("resume"); }
    void stop() override { calls.push_back("stop"); }

    xc::core::Result<void> seek(double sec, bool absolute) override {
        calls.push_back(absolute ? "seek:absolute" : "seek:relative");
        lastSeekSec_ = sec;
        return xc::core::Result<void>::ok();
    }

    void setVolume(int vol) override {
        calls.push_back("volume:" + std::to_string(vol));
        volume_ = vol;
    }

    double positionSec() const override { return positionSec_; }
    double durationSec() const override { return durationSec_; }

    void setEndCallback(std::function<void()> cb) override {
        endCallback_ = std::move(cb);
    }

    void setErrorCallback(std::function<void(std::string)> cb) override {
        errorCallback_ = std::move(cb);
    }

    std::vector<std::string> calls;
    double positionSec_{0.0};
    double durationSec_{100.0};
    std::string currentPath_;
    xc::core::MpvPreset lastPreset_;
    double lastSeekSec_{0.0};
    int volume_{0};

private:
    void* windowId_{nullptr};
    std::function<void()> endCallback_;
    std::function<void(std::string)> errorCallback_;
};

}  // namespace xc::player
