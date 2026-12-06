#include <string>

#include "mini_test.hpp"
#include "xinchuang/core/RepairPolicy.hpp"

namespace {

using namespace xc::core;

RepairContext needRemuxContext() {
    RepairContext ctx;
    ctx.disposition = Disposition::NeedRemux;
    ctx.slotAvailable = true;
    ctx.availableDiskBytes = 1024ULL * 1024ULL * 1024ULL;
    return ctx;
}

}  // namespace

// QA 补充测试：与 test_repair_policy.cpp 不重复。
// 关注点：多条短路条件同时成立时的优先级（前段必须压过后段）、
//        磁盘保守下界的精确边界、配额已满时的 reason 语义、各降级分支 reason 可区分。
int main() {
    RepairPolicy policy;
    constexpr Bytes kConservative = 256ULL * 1024ULL * 1024ULL;

    // --- 1. 短路 1 优先：非 NeedRemux 且其余全部失败条件都成立，仍须 Skip ---
    RepairContext first = needRemuxContext();
    first.disposition = Disposition::ParamRemedy;
    first.fingerprintCached = true;
    first.slotAvailable = false;
    first.availableDiskBytes = 0;
    first.cacheUsedBytes = kDefaultQuotaBytes * 2;
    EXPECT_EQ(policy.decide(first).decision, RepairDecision::Skip);

    RepairContext direct = first;
    direct.disposition = Disposition::DirectPlay;
    EXPECT_EQ(policy.decide(direct).decision, RepairDecision::Skip);

    // --- 2. 短路 2 优先：NeedRemux + 指纹命中 + 槽位忙 + 磁盘为 0 → Skip ---
    RepairContext cached = needRemuxContext();
    cached.fingerprintCached = true;
    cached.slotAvailable = false;
    cached.availableDiskBytes = 0;
    EXPECT_EQ(policy.decide(cached).decision, RepairDecision::Skip);

    // --- 3. 短路 3 优先：未命中 + 槽位忙 + 磁盘为 0 → DegradeBusy（先于磁盘判断） ---
    RepairContext busy = needRemuxContext();
    busy.slotAvailable = false;
    busy.availableDiskBytes = 0;
    EXPECT_EQ(policy.decide(busy).decision, RepairDecision::DegradeBusy);

    // --- 4. 磁盘保守下界精确边界 ---
    RepairContext atBoundary = needRemuxContext();
    atBoundary.availableDiskBytes = kConservative;
    EXPECT_EQ(policy.decide(atBoundary).decision, RepairDecision::RemuxNeeded);
    RepairContext belowBoundary = needRemuxContext();
    belowBoundary.availableDiskBytes = kConservative - 1;
    EXPECT_EQ(policy.decide(belowBoundary).decision, RepairDecision::DegradeNoSpace);

    // --- 5. 配额已满仍返回 RemuxNeeded，且 reason 明确提示上层执行淘汰 ---
    RepairContext fullQuota = needRemuxContext();
    fullQuota.cacheUsedBytes = kDefaultQuotaBytes;
    const RepairVerdict fullVerdict = policy.decide(fullQuota);
    EXPECT_EQ(fullVerdict.decision, RepairDecision::RemuxNeeded);
    EXPECT_TRUE(fullVerdict.reason.find("淘汰") != std::string::npos);

    // --- 6. 各降级分支 reason 非空且可区分（禁止用于控制流，仅状态栏/日志） ---
    const RepairVerdict skipVerdict = policy.decide(first);
    const RepairVerdict busyVerdict = policy.decide(busy);
    const RepairVerdict noSpaceVerdict = policy.decide(belowBoundary);
    EXPECT_FALSE(skipVerdict.reason.empty());
    EXPECT_FALSE(busyVerdict.reason.empty());
    EXPECT_FALSE(noSpaceVerdict.reason.empty());
    EXPECT_NE(skipVerdict.reason, busyVerdict.reason);
    EXPECT_NE(busyVerdict.reason, noSpaceVerdict.reason);
    EXPECT_NE(skipVerdict.reason, noSpaceVerdict.reason);

    return MINI_TEST_REPORT("test_qa_repair_policy");
}
