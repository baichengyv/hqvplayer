#include "xinchuang/core/ProfileRules.hpp"

#include <algorithm>
#include <utility>

#include "ProfileRuleTable.hpp"

namespace xc::core {
namespace {

int dispositionLevel(Disposition d) noexcept {
    switch (d) {
        case Disposition::DirectPlay: return 0;
        case Disposition::ParamRemedy: return 1;
        case Disposition::NeedRemux: return 2;
    }
    return 0;
}

bool isBadTimestamp(const TimestampHealth& t) noexcept {
    return !t.monotonic || t.negativeStart || t.hasJumps || !t.authoritative;
}

bool matchesRule(const RuleEntry& rule, const MediaProfile& profile) {
    if (rule.container && *rule.container != profile.container) {
        return false;
    }
    if (rule.requireRawEs && !MediaProfile::isRawEs(profile.container)) {
        return false;
    }
    if (rule.requireNoFrameRateMeta && profile.hasFrameRateMeta) {
        return false;
    }
    if (rule.requireBadTimestamp && !isBadTimestamp(profile.timestamp)) {
        return false;
    }
    if (rule.requireNoIndex &&
        (profile.hasIndex || MediaProfile::isRawEs(profile.container))) {
        // 裸流天然没有容器索引，属于预期现象，不应误判为索引损坏。
        return false;
    }
    if (rule.requireNoAudio && profile.hasAudio) {
        return false;
    }
    if (rule.requireLargeFile &&
        profile.fileSizeBytes <= kLargeFileThresholdBytes) {
        return false;
    }
    return true;
}

// 用预设默认值区分"未设置"与"显式设置为默认"，避免高优先级默认字段
// 误覆盖低优先级已设置字段。
bool isExplicitlySet(const std::string& value, const std::string& defaultValue) {
    return !value.empty() && value != defaultValue;
}

void mergePreset(MpvPreset& base, const MpvPreset& overridePreset) {
    static const MpvPreset defaults{};
    if (!overridePreset.demuxer.empty()) {
        base.demuxer = overridePreset.demuxer;
    }
    if (!overridePreset.format.empty()) {
        base.format = overridePreset.format;
    }
    if (overridePreset.framerate > 0) {
        base.framerate = overridePreset.framerate;
    }
    if (!overridePreset.fflags.empty()) {
        base.fflags = overridePreset.fflags;
    }
    if (isExplicitlySet(overridePreset.masterClock, defaults.masterClock)) {
        base.masterClock = overridePreset.masterClock;
    }
    if (isExplicitlySet(overridePreset.syncMode, defaults.syncMode)) {
        base.syncMode = overridePreset.syncMode;
    }
    if (isExplicitlySet(overridePreset.hwdecPolicy, defaults.hwdecPolicy)) {
        base.hwdecPolicy = overridePreset.hwdecPolicy;
    }
    for (const auto& option : overridePreset.extraOptions) {
        base.extraOptions.push_back(option);
    }
}

}  // namespace

ProfileRules::ProfileRules() : table_(kDefaultRules) {}

ProfileRules::ProfileRules(std::vector<RuleEntry> table)
    : table_(std::move(table)) {}

Disposition ProfileRules::evaluate(const MediaProfile& profile) const {
    const RuleEntry* best = nullptr;
    for (const auto& rule : table_) {
        if (!matchesRule(rule, profile)) {
            continue;
        }
        if (best == nullptr || rule.priority > best->priority) {
            best = &rule;
        }
    }
    return best == nullptr ? Disposition::DirectPlay : best->disposition;
}

Result<MpvPreset> ProfileRules::lookupPreset(const MediaProfile& profile,
                                             Disposition d) const {
    std::vector<const RuleEntry*> hits;
    hits.reserve(table_.size());
    for (const auto& rule : table_) {
        if (!matchesRule(rule, profile)) {
            continue;
        }
        // 只合并处置级别不高于目标级别的规则，保证 DirectPlay 不注入补救参数。
        if (dispositionLevel(rule.disposition) > dispositionLevel(d)) {
            continue;
        }
        hits.push_back(&rule);
    }
    std::sort(hits.begin(), hits.end(), [](const RuleEntry* a, const RuleEntry* b) {
        return a->priority < b->priority;
    });

    MpvPreset merged;
    for (const RuleEntry* rule : hits) {
        mergePreset(merged, rule->preset);
    }

    // 裸流帧率：画像有值取画像，否则用数据表兜底值（与 AppConfig 默认一致）。
    if (MediaProfile::isRawEs(profile.container) && merged.framerate == 0) {
        merged.framerate = profile.frameRate > 0.0
                               ? static_cast<int>(profile.frameRate)
                               : kRawEsDefaultFrameRate;
    }
    return Result<MpvPreset>::ok(merged);
}

const std::vector<RuleEntry>& ProfileRules::table() const noexcept {
    return table_;
}

}  // namespace xc::core
