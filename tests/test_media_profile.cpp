#include "xinchuang/core/MediaProfile.hpp"

#include "mini_test.hpp"

int main() {
    using namespace xc::core;

    MediaProfile normal;
    normal.container = Container::Mp4;
    normal.videoCodec = VideoCodec::H264;
    normal.hasIndex = true;
    normal.seekable = true;
    const std::string digest1 = normal.toDigestString();
    const std::string digest2 = normal.toDigestString();
    EXPECT_EQ(digest1, digest2);

    MediaProfile changed = normal;
    changed.frameRate = 25.0;
    changed.hasFrameRateMeta = true;
    EXPECT_NE(normal.toDigestString(), changed.toDigestString());

    MediaProfile timestampChanged = normal;
    timestampChanged.timestamp.hasJumps = true;
    EXPECT_NE(normal.toDigestString(), timestampChanged.toDigestString());

    const MediaProfile h264 = MediaProfile::guessByExtension(".h264", 12345);
    EXPECT_FALSE(h264.probeSucceeded);
    EXPECT_EQ(h264.container, Container::EsH264);
    EXPECT_EQ(h264.videoCodec, VideoCodec::H264);
    EXPECT_FALSE(h264.hasIndex);
    EXPECT_EQ(h264.fileSizeBytes, static_cast<Bytes>(12345));

    const MediaProfile h265 = MediaProfile::guessByExtension(".HEVC", 999);
    EXPECT_EQ(h265.container, Container::EsH265);
    EXPECT_EQ(h265.videoCodec, VideoCodec::H2658Bit);

    const MediaProfile mp4 = MediaProfile::guessByExtension(".mp4", 0);
    EXPECT_EQ(mp4.container, Container::Mp4);
    EXPECT_TRUE(mp4.hasIndex);

    const MediaProfile unknown = MediaProfile::guessByExtension(".xyz", 0);
    EXPECT_EQ(unknown.container, Container::Unknown);

    EXPECT_TRUE(MediaProfile::isRawEs(Container::EsH264));
    EXPECT_TRUE(MediaProfile::isRawEs(Container::EsH265));
    EXPECT_FALSE(MediaProfile::isRawEs(Container::Mp4));

    return MINI_TEST_REPORT("test_media_profile");
}
