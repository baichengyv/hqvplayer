#include "xinchuang/app/AppConfig.hpp"

namespace xc::app {

xc::core::Result<void> validateConfig(const AppConfig& cfg) {
    using xc::core::Result;
    using xc::core::ResultCode;
    if (cfg.ffprobePath.empty()) {
        return Result<void>::fail(ResultCode::InvalidArgument, "ffprobe 路径为空");
    }
    if (cfg.ffmpegPath.empty()) {
        return Result<void>::fail(ResultCode::InvalidArgument, "ffmpeg 路径为空");
    }
    if (cfg.cacheDir.empty()) {
        return Result<void>::fail(ResultCode::InvalidArgument, "缓存目录为空");
    }
    if (cfg.cacheQuota == 0) {
        return Result<void>::fail(ResultCode::InvalidArgument, "缓存配额为零");
    }
    if (cfg.probeTimeoutMs <= 0) {
        return Result<void>::fail(ResultCode::InvalidArgument, "探测超时须为正数");
    }
    if (cfg.defaultFrameRate <= 0.0) {
        return Result<void>::fail(ResultCode::InvalidArgument, "默认帧率须为正数");
    }
    if (cfg.rollbackToleranceSec < 0.0) {
        return Result<void>::fail(ResultCode::InvalidArgument, "回退容忍不可为负");
    }
    return Result<void>::ok();
}

}  // namespace xc::app
