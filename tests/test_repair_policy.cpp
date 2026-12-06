#include "xinchuang/core/RepairPolicy.hpp"

#include "mini_test.hpp"

int main() {
    using namespace xc::core;

    RepairPolicy policy;

    RepairContext ctx;
    ctx.disposition = Disposition::NeedRemux;
    ctx.slotAvailable = true;
    ctx.availableDiskBytes = 1024ULL * 1024ULL * 1024ULL;

    EXPECT_EQ(policy.decide(ctx).decision, RepairDecision::RemuxNeeded);

    // 短路 1：非 NeedRemux 直接 Skip。
    RepairContext direct = ctx;
    direct.disposition = Disposition::DirectPlay;
    EXPECT_EQ(policy.decide(direct).decision, RepairDecision::Skip);
    RepairContext param = ctx;
    param.disposition = Disposition::ParamRemedy;
    EXPECT_EQ(policy.decide(param).decision, RepairDecision::Skip);

    // 短路 2：指纹命中直接 Skip。
    RepairContext cached = ctx;
    cached.fingerprintCached = true;
    EXPECT_EQ(policy.decide(cached).decision, RepairDecision::Skip);

    // 短路 3：槽位占满 DegradeBusy，不排队。
    RepairContext busy = ctx;
    busy.slotAvailable = false;
    EXPECT_EQ(policy.decide(busy).decision, RepairDecision::DegradeBusy);

    // 短路 4：磁盘不足 DegradeNoSpace（低于 256 MB 保守下界）。
    RepairContext noSpace = ctx;
    noSpace.availableDiskBytes = 100ULL * 1024ULL * 1024ULL;
    EXPECT_EQ(policy.decide(noSpace).decision, RepairDecision::DegradeNoSpace);

    // 配额已满：仍返回 RemuxNeeded，由上层先执行淘汰计划。
    RepairContext fullQuota = ctx;
    fullQuota.cacheUsedBytes = kDefaultQuotaBytes;
    RepairVerdict verdict = policy.decide(fullQuota);
    EXPECT_EQ(verdict.decision, RepairDecision::RemuxNeeded);
    EXPECT_FALSE(verdict.reason.empty());

    return MINI_TEST_REPORT("test_repair_policy");
}
