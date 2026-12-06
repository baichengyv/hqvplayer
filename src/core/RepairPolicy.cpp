#include "xinchuang/core/RepairPolicy.hpp"

namespace xc::core {
namespace {

// 保守的代理空间需求下界，对应设计中的 max(代理预估, 256 MB) 简化式。
// 真实系数需用真实坏样本实测校准（设计文档第 8 节待明确事项 3）。
constexpr Bytes kConservativeRequiredBytes = 256ULL * 1024ULL * 1024ULL;

}  // namespace

RepairVerdict RepairPolicy::decide(const RepairContext& ctx) const {
    // 短路顺序为强约定，不可调整。
    if (ctx.disposition != Disposition::NeedRemux) {
        return RepairVerdict{RepairDecision::Skip, "无需重封装"};
    }
    if (ctx.fingerprintCached) {
        return RepairVerdict{RepairDecision::Skip, "指纹命中缓存"};
    }
    if (!ctx.slotAvailable) {
        return RepairVerdict{RepairDecision::DegradeBusy,
                             "并发槽位占满，本轮放弃修复"};
    }
    if (ctx.availableDiskBytes < kConservativeRequiredBytes) {
        return RepairVerdict{RepairDecision::DegradeNoSpace,
                             "磁盘空间不足，保留原文件播放"};
    }
    if (ctx.cacheUsedBytes >= ctx.quotaBytes) {
        // 配额已满：仍返回 RemuxNeeded，但由上层先执行 planEviction 后再判。
        return RepairVerdict{RepairDecision::RemuxNeeded,
                             "配额已满，上层需先执行淘汰计划"};
    }
    return RepairVerdict{RepairDecision::RemuxNeeded, "触发后台重封装"};
}

}  // namespace xc::core
