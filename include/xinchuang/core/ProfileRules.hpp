#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "xinchuang/core/Disposition.hpp"
#include "xinchuang/core/MediaProfile.hpp"
#include "xinchuang/core/Types.hpp"

namespace xc::core {

// mpv 启动参数预设。空字符串 / 0 表示该字段不注入。
struct MpvPreset {
    std::string demuxer;
    std::string format;
    int framerate{0};
    std::string fflags;
    std::string masterClock{"audio"};
    std::string syncMode{"audio"};
    std::string hwdecPolicy{"auto-safe"};
    std::vector<std::pair<std::string, std::string>> extraOptions;
};

// 一条画像规则。可选维度未设置时不参与匹配。
struct RuleEntry {
    std::string id;
    int priority{0};
    std::optional<Container> container;
    bool requireRawEs{false};
    bool requireNoFrameRateMeta{false};
    bool requireBadTimestamp{false};
    bool requireNoIndex{false};
    bool requireNoAudio{false};
    bool requireLargeFile{false};
    Disposition disposition{Disposition::DirectPlay};
    MpvPreset preset;
};

class ProfileRules {
public:
    ProfileRules();
    explicit ProfileRules(std::vector<RuleEntry> table);

    // 取所有命中规则中 priority 最高者的 disposition。
    Disposition evaluate(const MediaProfile& profile) const;
    // 按 priority 从低到高合并命中规则的预设字段，高优先级覆盖。
    Result<MpvPreset> lookupPreset(const MediaProfile& profile,
                                   Disposition d) const;
    const std::vector<RuleEntry>& table() const noexcept;

private:
    std::vector<RuleEntry> table_;
};

}  // namespace xc::core
