#pragma once

// mpv 参数预设数据表（非业务代码，可独立替换）。
#include "xinchuang/core/ProfileRules.hpp"

namespace xc::core {
namespace preset_table {

static const MpvPreset kEmpty{};

static const MpvPreset kRawEsH264 = [] {
    MpvPreset p;
    p.demuxer = "lavf";
    p.format = "h264";
    return p;
}();

static const MpvPreset kRawEsH265 = [] {
    MpvPreset p;
    p.demuxer = "lavf";
    p.format = "hevc";
    return p;
}();

static const MpvPreset kBadTimestamp = [] {
    MpvPreset p;
    p.fflags = "+genpts+igndts";
    p.masterClock = "audio";
    return p;
}();

static const MpvPreset kNoAudio = [] {
    MpvPreset p;
    p.masterClock = "no-audio";
    p.syncMode = "lenient";
    return p;
}();

// 索引损坏时的"先播"尽力预设：不阻塞首帧，先出画面再后台重封装。
static const MpvPreset kBestEffort = [] {
    MpvPreset p;
    p.fflags = "+genpts+igndts";
    p.syncMode = "lenient";
    p.extraOptions.emplace_back("demuxer-lavf-o", "ignore_editlist=1");
    return p;
}();

}  // namespace preset_table
}  // namespace xc::core
