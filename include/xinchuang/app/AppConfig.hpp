#pragma once

#include <string>

#include "xinchuang/core/LruProxyCache.hpp"
#include "xinchuang/core/Types.hpp"

namespace xc::app {

struct AppConfig {
    // 基线默认值；入口装配层可由 XC_FFPROBE 环境变量覆盖，字段语义不变。
    std::string ffprobePath{"/opt/hqvplayer/bin/ffprobe"};
    // 基线默认值；入口装配层可由 XC_FFMPEG 环境变量覆盖，字段语义不变。
    std::string ffmpegPath{"/opt/hqvplayer/bin/ffmpeg"};
    // 由入口装配层按 XC_CACHE_DIR / XDG 缓存目录注入，字段语义不变。
    std::string cacheDir;
    xc::core::Bytes cacheQuota{xc::core::kDefaultQuotaBytes};
    int probeTimeoutMs{2000};
    double defaultFrameRate{25.0};
    double rollbackToleranceSec{3.0};
};

// 配置校验：路径不得为空，超时须为正，容忍阈值非负。
xc::core::Result<void> validateConfig(const AppConfig& cfg);

}  // namespace xc::app
