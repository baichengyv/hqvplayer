#include <string>
#include <vector>

#include "mini_test.hpp"
#include "xinchuang/core/ProfileRules.hpp"

namespace {

xc::core::MediaProfile ordinaryProfile() {
    xc::core::MediaProfile p;
    p.container = xc::core::Container::Mp4;
    p.videoCodec = xc::core::VideoCodec::H264;
    p.audioCodec = xc::core::AudioCodec::Aac;
    p.hasIndex = true;
    p.seekable = true;
    p.hasAudio = true;
    return p;
}

}  // namespace

// QA 补充测试：与 test_profile_rules.cpp 不重复。
// 关注点：未知画像/扩展名降级画像的处置、H265 叠加组合（帧率取画像值）、
//        自定义表的高优先级覆盖低优先级同名字段、evaluate 取最高 priority 的 disposition、
//        DirectPlay 查表不混入高处置级别预设。
int main() {
    using namespace xc::core;

    ProfileRules defaults;

    // --- 1. 未知容器画像走 DirectPlay 默认，不注入任何补救参数 ---
    MediaProfile unknown = ordinaryProfile();
    unknown.container = Container::Unknown;
    EXPECT_EQ(defaults.evaluate(unknown), Disposition::DirectPlay);
    const Result<MpvPreset> unknownPreset =
        defaults.lookupPreset(unknown, Disposition::DirectPlay);
    EXPECT_TRUE(unknownPreset.isOk());
    EXPECT_TRUE(unknownPreset.value.demuxer.empty());
    EXPECT_TRUE(unknownPreset.value.format.empty());
    EXPECT_TRUE(unknownPreset.value.fflags.empty());
    EXPECT_EQ(unknownPreset.value.masterClock, std::string("audio"));
    EXPECT_EQ(unknownPreset.value.syncMode, std::string("audio"));
    EXPECT_EQ(unknownPreset.value.hwdecPolicy, std::string("auto-safe"));
    EXPECT_TRUE(unknownPreset.value.extraOptions.empty());

    // --- 2. 扩展名降级画像：authoritative=false 视为时间戳异常，走 ParamRemedy ---
    MediaProfile degraded = MediaProfile::guessByExtension(".xyz", 1024);
    degraded.hasIndex = true;   // 隔离索引维度
    degraded.hasAudio = true;   // 隔离音轨维度
    EXPECT_FALSE(degraded.probeSucceeded);
    EXPECT_FALSE(degraded.timestamp.authoritative);
    EXPECT_EQ(defaults.evaluate(degraded), Disposition::ParamRemedy);
    const Result<MpvPreset> degradedPreset =
        defaults.lookupPreset(degraded, Disposition::ParamRemedy);
    EXPECT_EQ(degradedPreset.value.fflags, std::string("+genpts+igndts"));
    EXPECT_TRUE(degradedPreset.value.extraOptions.empty());  // 不得混入 NeedRemux 预设

    // --- 3. 三条件叠加的另一种组合：裸 H265 + negativeStart + 无音轨 + 画像帧率 50 ---
    MediaProfile stacked;
    stacked.container = Container::EsH265;
    stacked.videoCodec = VideoCodec::H2658Bit;
    stacked.frameRate = 50.0;
    stacked.hasFrameRateMeta = true;
    stacked.timestamp.negativeStart = true;
    stacked.hasIndex = false;  // 裸流天然无索引，不应触发 NeedRemux
    stacked.hasAudio = false;
    EXPECT_EQ(defaults.evaluate(stacked), Disposition::ParamRemedy);
    const Result<MpvPreset> stackedPreset =
        defaults.lookupPreset(stacked, Disposition::ParamRemedy);
    EXPECT_EQ(stackedPreset.value.format, std::string("hevc"));
    EXPECT_EQ(stackedPreset.value.framerate, 50);  // 取画像值而非兜底 25
    EXPECT_EQ(stackedPreset.value.fflags, std::string("+genpts+igndts"));
    EXPECT_EQ(stackedPreset.value.masterClock, std::string("no-audio"));
    EXPECT_EQ(stackedPreset.value.syncMode, std::string("lenient"));
    EXPECT_TRUE(stackedPreset.value.extraOptions.empty());

    // --- 4. 高优先级预设覆盖低优先级同名字段（自定义表），且与表顺序无关 ---
    RuleEntry low;
    low.id = "qa-low";
    low.priority = 1;
    low.disposition = Disposition::ParamRemedy;
    low.preset.format = "h264";
    low.preset.framerate = 24;
    low.preset.fflags = "low-fflags";
    low.preset.extraOptions.emplace_back("from-low", "1");

    RuleEntry high;
    high.id = "qa-high";
    high.priority = 10;
    high.disposition = Disposition::ParamRemedy;
    high.preset.format = "hevc";
    high.preset.framerate = 50;
    high.preset.fflags = "high-fflags";
    high.preset.extraOptions.emplace_back("from-high", "2");

    ProfileRules ordered({low, high});
    ProfileRules reversed({high, low});
    const MediaProfile probe = ordinaryProfile();
    const Result<MpvPreset> merged = ordered.lookupPreset(probe, Disposition::ParamRemedy);
    const Result<MpvPreset> mergedReversed =
        reversed.lookupPreset(probe, Disposition::ParamRemedy);
    EXPECT_TRUE(merged.isOk());
    EXPECT_EQ(merged.value.format, std::string("hevc"));
    EXPECT_EQ(merged.value.framerate, 50);
    EXPECT_EQ(merged.value.fflags, std::string("high-fflags"));
    EXPECT_EQ(mergedReversed.value.format, merged.value.format);
    EXPECT_EQ(mergedReversed.value.fflags, merged.value.fflags);
    // extraOptions 累加，不去重。
    EXPECT_EQ(merged.value.extraOptions.size(), static_cast<std::size_t>(2));
    EXPECT_EQ(merged.value.extraOptions[0].first, std::string("from-low"));
    EXPECT_EQ(merged.value.extraOptions[1].first, std::string("from-high"));

    // --- 5. evaluate 取所有命中规则中 priority 最高者的 disposition ---
    RuleEntry directHigh;
    directHigh.id = "qa-direct-high";
    directHigh.priority = 100;
    directHigh.disposition = Disposition::DirectPlay;
    RuleEntry remuxLow;
    remuxLow.id = "qa-remux-low";
    remuxLow.priority = 1;
    remuxLow.disposition = Disposition::NeedRemux;
    ProfileRules priorityRules({remuxLow, directHigh});
    EXPECT_EQ(priorityRules.evaluate(probe), Disposition::DirectPlay);

    // --- 6. 即便画像匹配 NeedRemux 规则，以 DirectPlay 查表也不得注入补救参数 ---
    MediaProfile brokenIndex = ordinaryProfile();
    brokenIndex.hasIndex = false;
    EXPECT_EQ(defaults.evaluate(brokenIndex), Disposition::NeedRemux);
    const Result<MpvPreset> directForBroken =
        defaults.lookupPreset(brokenIndex, Disposition::DirectPlay);
    EXPECT_TRUE(directForBroken.value.fflags.empty());
    EXPECT_TRUE(directForBroken.value.demuxer.empty());
    EXPECT_TRUE(directForBroken.value.extraOptions.empty());
    EXPECT_EQ(directForBroken.value.hwdecPolicy, std::string("auto-safe"));

    return MINI_TEST_REPORT("test_qa_profile_rules");
}
