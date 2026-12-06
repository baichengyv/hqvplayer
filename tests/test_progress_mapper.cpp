#include "xinchuang/core/ProgressMapper.hpp"

#include "mini_test.hpp"

int main() {
    using namespace xc::core;

    ProgressMapper mapper;
    EXPECT_DOUBLE_EQ(mapper.toleranceSec(), 3.0);

    // 30/100 -> 目标 60 秒；最近关键帧 57 -> 回退 3 秒，边界可接受。
    const std::vector<double> keyframesNear{0.0, 10.0, 57.0};
    ProgressMapping boundary = mapper.map(30.0, 100.0, 200.0, keyframesNear);
    EXPECT_DOUBLE_EQ(boundary.proxyPositionSec, 57.0);
    EXPECT_DOUBLE_EQ(boundary.rollbackSec, 3.0);
    EXPECT_TRUE(boundary.acceptable);
    EXPECT_TRUE(mapper.withinTolerance(3.0));

    // 回退 5 秒：不可接受，上层应放弃切换。
    const std::vector<double> keyframesFar{0.0, 10.0, 55.0};
    ProgressMapping tooFar = mapper.map(30.0, 100.0, 200.0, keyframesFar);
    EXPECT_DOUBLE_EQ(tooFar.proxyPositionSec, 55.0);
    EXPECT_DOUBLE_EQ(tooFar.rollbackSec, 5.0);
    EXPECT_FALSE(tooFar.acceptable);
    EXPECT_FALSE(mapper.withinTolerance(3.01));

    // 无关键帧：直接比例映射，回退为 0。
    ProgressMapping noKeyframes = mapper.map(30.0, 100.0, 200.0, {});
    EXPECT_DOUBLE_EQ(noKeyframes.proxyPositionSec, 60.0);
    EXPECT_DOUBLE_EQ(noKeyframes.rollbackSec, 0.0);
    EXPECT_TRUE(noKeyframes.acceptable);

    // 时长未知：退化为 proxyDuration == originalPos。
    ProgressMapping unknownDuration = mapper.map(42.0, 0.0, 300.0, {});
    EXPECT_DOUBLE_EQ(unknownDuration.proxyPositionSec, 42.0);

    // 超过原始时长时比值截断为 1。
    ProgressMapping clamped = mapper.map(150.0, 100.0, 200.0, {});
    EXPECT_DOUBLE_EQ(clamped.proxyPositionSec, 200.0);

    // 所有关键帧都在目标之后：退回到 0，由容忍阈值决定是否切换。
    const std::vector<double> laterKeyframes{70.0, 90.0};
    ProgressMapping fallback = mapper.map(30.0, 100.0, 200.0, laterKeyframes);
    EXPECT_DOUBLE_EQ(fallback.proxyPositionSec, 0.0);
    EXPECT_DOUBLE_EQ(fallback.rollbackSec, 60.0);
    EXPECT_FALSE(fallback.acceptable);

    // 自定义容忍阈值。
    ProgressMapper strictMapper(1.0);
    EXPECT_FALSE(strictMapper.withinTolerance(3.0));

    return MINI_TEST_REPORT("test_progress_mapper");
}
