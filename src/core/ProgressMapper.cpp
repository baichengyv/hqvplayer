#include "xinchuang/core/ProgressMapper.hpp"

#include <cmath>

namespace xc::core {

ProgressMapper::ProgressMapper(double toleranceSec) : toleranceSec_(toleranceSec) {}

ProgressMapping ProgressMapper::map(
    double originalPosSec,
    double originalDurationSec,
    double proxyDurationSec,
    const std::vector<double>& keyframePositionsSec) const {
    ProgressMapping result;

    if (originalPosSec < 0.0) {
        originalPosSec = 0.0;
    }

    double target = 0.0;
    if (originalDurationSec > 0.0) {
        double ratio = originalPosSec / originalDurationSec;
        if (ratio > 1.0) {
            ratio = 1.0;
        }
        target = ratio * proxyDurationSec;
    } else {
        // 时长未知或为 0：按 proxyDuration == originalPos 退化处理。
        target = originalPosSec;
    }

    if (keyframePositionsSec.empty()) {
        result.proxyPositionSec = target;
        result.rollbackSec = 0.0;
    } else {
        bool found = false;
        double best = 0.0;
        for (double keyframe : keyframePositionsSec) {
            if (keyframe <= target && (!found || keyframe > best)) {
                best = keyframe;
                found = true;
            }
        }
        if (found) {
            result.proxyPositionSec = best;
            result.rollbackSec = target - best;
        } else {
            // 所有关键帧都在目标之后：退回到 0，由上层按容忍阈值决定是否切换。
            result.proxyPositionSec = 0.0;
            result.rollbackSec = target;
        }
    }

    result.acceptable = withinTolerance(result.rollbackSec);
    return result;
}

bool ProgressMapper::withinTolerance(double rollbackSec) const noexcept {
    // 等于阈值判可接受；小于 0 视为异常，仍按 0 处理。
    const double normalized = rollbackSec < 0.0 ? 0.0 : rollbackSec;
    return normalized <= toleranceSec_;
}

double ProgressMapper::toleranceSec() const noexcept { return toleranceSec_; }

}  // namespace xc::core
