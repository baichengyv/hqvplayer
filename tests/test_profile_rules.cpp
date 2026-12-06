#include "xinchuang/core/ProfileRules.hpp"

#include "mini_test.hpp"

int main() {
    using namespace xc::core;

    ProfileRules rules;

    MediaProfile normal;
    normal.container = Container::Mp4;
    normal.hasIndex = true;
    normal.seekable = true;
    normal.hasAudio = true;
    EXPECT_EQ(rules.evaluate(normal), Disposition::DirectPlay);

    MediaProfile rawH264;
    rawH264.container = Container::EsH264;
    rawH264.videoCodec = VideoCodec::H264;
    rawH264.frameRate = 30.0;
    rawH264.hasAudio = true;
    EXPECT_EQ(rules.evaluate(rawH264), Disposition::ParamRemedy);
    Result<MpvPreset> rawPreset = rules.lookupPreset(rawH264, Disposition::ParamRemedy);
    EXPECT_TRUE(rawPreset.isOk());
    EXPECT_EQ(rawPreset.value.format, std::string("h264"));
    EXPECT_EQ(rawPreset.value.demuxer, std::string("lavf"));
    EXPECT_EQ(rawPreset.value.framerate, 30);

    MediaProfile badTimestamp = normal;
    badTimestamp.timestamp.monotonic = false;
    badTimestamp.timestamp.hasJumps = true;
    EXPECT_EQ(rules.evaluate(badTimestamp), Disposition::ParamRemedy);
    Result<MpvPreset> tsPreset = rules.lookupPreset(badTimestamp, Disposition::ParamRemedy);
    EXPECT_TRUE(tsPreset.value.fflags.find("+genpts") != std::string::npos);

    MediaProfile noAudio = normal;
    noAudio.hasAudio = false;
    EXPECT_EQ(rules.evaluate(noAudio), Disposition::ParamRemedy);
    Result<MpvPreset> audioPreset = rules.lookupPreset(noAudio, Disposition::ParamRemedy);
    EXPECT_EQ(audioPreset.value.masterClock, std::string("no-audio"));
    EXPECT_EQ(audioPreset.value.syncMode, std::string("lenient"));

    MediaProfile brokenIndex = normal;
    brokenIndex.hasIndex = false;
    EXPECT_EQ(rules.evaluate(brokenIndex), Disposition::NeedRemux);
    Result<MpvPreset> bestEffort = rules.lookupPreset(brokenIndex, Disposition::NeedRemux);
    EXPECT_TRUE(bestEffort.isOk());
    EXPECT_FALSE(bestEffort.value.extraOptions.empty());

    // 叠加：裸流 + 时间戳异常 + 无音轨，必须同时生效。
    MediaProfile stacked;
    stacked.container = Container::EsH264;
    stacked.videoCodec = VideoCodec::H264;
    stacked.frameRate = 0.0;
    stacked.hasFrameRateMeta = false;
    stacked.timestamp.monotonic = false;
    stacked.timestamp.hasJumps = true;
    stacked.hasAudio = false;
    stacked.hasIndex = false;
    // 裸流无索引不触发重封装，最高优先级为无音轨规则（ParamRemedy）。
    EXPECT_EQ(rules.evaluate(stacked), Disposition::ParamRemedy);
    Result<MpvPreset> stackedPreset = rules.lookupPreset(stacked, Disposition::ParamRemedy);
    EXPECT_EQ(stackedPreset.value.format, std::string("h264"));
    EXPECT_EQ(stackedPreset.value.framerate, 25);
    EXPECT_EQ(stackedPreset.value.fflags, std::string("+genpts+igndts"));
    EXPECT_EQ(stackedPreset.value.masterClock, std::string("no-audio"));
    EXPECT_EQ(stackedPreset.value.syncMode, std::string("lenient"));

    // DirectPlay 不注入补救参数。
    Result<MpvPreset> directPreset = rules.lookupPreset(normal, Disposition::DirectPlay);
    EXPECT_TRUE(directPreset.value.format.empty());
    EXPECT_TRUE(directPreset.value.fflags.empty());

    // 自定义表注入。
    RuleEntry custom;
    custom.id = "custom";
    custom.priority = 99;
    custom.disposition = Disposition::NeedRemux;
    ProfileRules customRules({custom});
    EXPECT_EQ(customRules.table().size(), static_cast<std::size_t>(1));
    EXPECT_EQ(customRules.evaluate(normal), Disposition::NeedRemux);

    return MINI_TEST_REPORT("test_profile_rules");
}
