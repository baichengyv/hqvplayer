#pragma once

#include <vector>

namespace xc::core {

constexpr double kDefaultRollbackToleranceSec = 3.0;

struct ProgressMapping {
    double proxyPositionSec{0.0};
    double rollbackSec{0.0};
    bool acceptable{false};
};

class ProgressMapper {
public:
    explicit ProgressMapper(double toleranceSec = kDefaultRollbackToleranceSec);

    ProgressMapping map(double originalPosSec,
                        double originalDurationSec,
                        double proxyDurationSec,
                        const std::vector<double>& keyframePositionsSec) const;

    bool withinTolerance(double rollbackSec) const noexcept;
    double toleranceSec() const noexcept;

private:
    double toleranceSec_;
};

}  // namespace xc::core
