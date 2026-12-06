#include <vector>

#include "mini_test.hpp"
#include "xinchuang/core/ProgressMapper.hpp"

// QA 补充测试：与 test_progress_mapper.cpp 不重复。
// 关注点：容忍阈值的微小区分与负值归一化、乱序/重复/恰好命中的关键帧集合、
//        origDur=0 且带关键帧的退化映射、负原始位置钳零、容忍阈值 0 的严格模式。
int main() {
    using namespace xc::core;

    ProgressMapper mapper;

    // --- 1. 阈值边界：==3.0 可接受，>3.0 不可接受，负值归一化为 0 ---
    EXPECT_TRUE(mapper.withinTolerance(3.0));
    EXPECT_TRUE(mapper.withinTolerance(2.999999));
    EXPECT_FALSE(mapper.withinTolerance(3.000001));
    EXPECT_TRUE(mapper.withinTolerance(-5.0));

    // 经 map 路径再次验证边界：ratio=0.3、proxyDur=200 → target=60。
    const ProgressMapping exactBoundary = mapper.map(30.0, 100.0, 200.0, {57.0});
    EXPECT_DOUBLE_EQ(exactBoundary.rollbackSec, 3.0);
    EXPECT_TRUE(exactBoundary.acceptable);
    const ProgressMapping overBoundary = mapper.map(30.0, 100.0, 200.0, {56.9});
    EXPECT_FALSE(overBoundary.acceptable);

    // --- 2. 无关键帧时按不同比例线性映射 ---
    const ProgressMapping quarter = mapper.map(15.0, 60.0, 120.0, {});
    EXPECT_DOUBLE_EQ(quarter.proxyPositionSec, 30.0);
    EXPECT_DOUBLE_EQ(quarter.rollbackSec, 0.0);
    EXPECT_TRUE(quarter.acceptable);
    const ProgressMapping third = mapper.map(20.0, 60.0, 300.0, {});
    EXPECT_DOUBLE_EQ(third.proxyPositionSec, 100.0);

    // --- 3. 关键帧集合：乱序 + 重复 + 取 <= target 的最大值 ---
    // target=60；候选 {10,20,50,50,70,80} 中 <=60 的最大值是 50。
    const std::vector<double> unsortedKeyframes{80.0, 20.0, 50.0, 50.0, 10.0, 70.0};
    const ProgressMapping bestBelow = mapper.map(30.0, 100.0, 200.0, unsortedKeyframes);
    EXPECT_DOUBLE_EQ(bestBelow.proxyPositionSec, 50.0);
    EXPECT_DOUBLE_EQ(bestBelow.rollbackSec, 10.0);
    EXPECT_FALSE(bestBelow.acceptable);
    // 关键帧恰好等于 target：回退 0，必须可接受。
    const ProgressMapping exactKeyframe = mapper.map(30.0, 100.0, 200.0, {10.0, 60.0, 70.0});
    EXPECT_DOUBLE_EQ(exactKeyframe.proxyPositionSec, 60.0);
    EXPECT_DOUBLE_EQ(exactKeyframe.rollbackSec, 0.0);
    EXPECT_TRUE(exactKeyframe.acceptable);

    // --- 4. origDur=0 的退化输入不崩溃，且关键帧仍生效 ---
    // target = originalPos = 42；<=42 的最大关键帧是 40，回退 2 秒可接受。
    const ProgressMapping zeroDuration =
        mapper.map(42.0, 0.0, 300.0, {0.0, 40.0, 45.0});
    EXPECT_DOUBLE_EQ(zeroDuration.proxyPositionSec, 40.0);
    EXPECT_DOUBLE_EQ(zeroDuration.rollbackSec, 2.0);
    EXPECT_TRUE(zeroDuration.acceptable);
    // origDur 为负同样按退化处理，不产生除零或 NaN。
    const ProgressMapping negativeDuration = mapper.map(12.0, -5.0, 300.0, {});
    EXPECT_DOUBLE_EQ(negativeDuration.proxyPositionSec, 12.0);
    EXPECT_DOUBLE_EQ(negativeDuration.rollbackSec, 0.0);

    // --- 5. 负原始位置钳零 ---
    const ProgressMapping clampedNegative = mapper.map(-10.0, 0.0, 300.0, {});
    EXPECT_DOUBLE_EQ(clampedNegative.proxyPositionSec, 0.0);
    EXPECT_TRUE(clampedNegative.acceptable);

    // --- 6. 容忍阈值 0 的严格模式：只有零回退可接受 ---
    ProgressMapper strict(0.0);
    EXPECT_DOUBLE_EQ(strict.toleranceSec(), 0.0);
    EXPECT_TRUE(strict.withinTolerance(0.0));
    EXPECT_FALSE(strict.withinTolerance(0.0001));
    EXPECT_TRUE(strict.map(30.0, 100.0, 200.0, {60.0}).acceptable);
    EXPECT_FALSE(strict.map(30.0, 100.0, 200.0, {59.9}).acceptable);

    return MINI_TEST_REPORT("test_qa_progress_mapper");
}
