#pragma once

// 画像规则数据表（非业务代码，可独立替换）。
#include <vector>

#include "xinchuang/core/ProfileRules.hpp"
#include "MpvPresetTable.hpp"

namespace xc::core {

// 超大文件阈值：fileSizeBytes 超过该值视为大文件（本轮规则未使用，P1 预留）。
constexpr Bytes kLargeFileThresholdBytes = 2ULL * 1024ULL * 1024ULL * 1024ULL;
// 裸流无帧率元数据时的兜底帧率，与 AppConfig::defaultFrameRate 保持一致。
constexpr int kRawEsDefaultFrameRate = 25;

// 优先级约定：normal=0，裸流=10，时间戳异常=20，无音轨=30，索引损坏=40。
// evaluate 取最高优先级；lookupPreset 按优先级低→高合并，保证三类问题可叠加。
static const std::vector<RuleEntry> kDefaultRules = [] {
    std::vector<RuleEntry> rules;
    rules.reserve(6);
    {
        RuleEntry r;
        r.id = "normal";
        r.priority = 0;
        r.disposition = Disposition::DirectPlay;
        r.preset = preset_table::kEmpty;
        rules.push_back(r);
    }
    {
        RuleEntry r;
        r.id = "raw-es-h264";
        r.priority = 10;
        r.container = Container::EsH264;
        r.requireRawEs = true;
        r.disposition = Disposition::ParamRemedy;
        r.preset = preset_table::kRawEsH264;
        rules.push_back(r);
    }
    {
        RuleEntry r;
        r.id = "raw-es-h265";
        r.priority = 10;
        r.container = Container::EsH265;
        r.requireRawEs = true;
        r.disposition = Disposition::ParamRemedy;
        r.preset = preset_table::kRawEsH265;
        rules.push_back(r);
    }
    {
        RuleEntry r;
        r.id = "bad-timestamp";
        r.priority = 20;
        r.requireBadTimestamp = true;
        r.disposition = Disposition::ParamRemedy;
        r.preset = preset_table::kBadTimestamp;
        rules.push_back(r);
    }
    {
        RuleEntry r;
        r.id = "no-audio";
        r.priority = 30;
        r.requireNoAudio = true;
        r.disposition = Disposition::ParamRemedy;
        r.preset = preset_table::kNoAudio;
        rules.push_back(r);
    }
    {
        RuleEntry r;
        r.id = "broken-index";
        r.priority = 40;
        r.requireNoIndex = true;
        r.disposition = Disposition::NeedRemux;
        r.preset = preset_table::kBestEffort;
        rules.push_back(r);
    }
    return rules;
}();

}  // namespace xc::core
