#include "xinchuang/core/FileFingerprint.hpp"

#include "mini_test.hpp"

int main() {
    using namespace xc::core;

    MediaProfile profile;
    profile.container = Container::Mp4;
    profile.videoCodec = VideoCodec::H264;
    profile.hasIndex = true;

    const ProfileDigest d1 = FileFingerprint::digest(profile);
    const ProfileDigest d2 = FileFingerprint::digest(profile);
    EXPECT_EQ(d1.value, d2.value);
    EXPECT_EQ(d1.value.size(), static_cast<std::size_t>(16));

    MediaProfile other = profile;
    other.frameRate = 30.0;
    EXPECT_NE(FileFingerprint::digest(other).value, d1.value);

    FileMeta meta;
    meta.size = 4096;
    meta.mtimeNs = 1700000000123456789ULL;
    meta.inode = 8899;
    meta.path = "/data/nvr/2026-12-05.mp4";

    const Fingerprint fp1 = FileFingerprint::compute(meta, d1);
    const Fingerprint fp2 = FileFingerprint::compute(meta, d1);
    EXPECT_EQ(fp1.value, fp2.value);
    EXPECT_EQ(fp1.value.size(), static_cast<std::size_t>(32));

    FileMeta metaSame = meta;
    FileMeta metaDifferent = meta;
    metaDifferent.size += 1;
    EXPECT_TRUE(FileFingerprint::metaMatches(meta, metaSame));
    EXPECT_FALSE(FileFingerprint::metaMatches(meta, metaDifferent));

    Fingerprint otherFp = fp1;
    otherFp.value[0] = otherFp.value[0] == '0' ? '1' : '0';
    EXPECT_FALSE(FileFingerprint::matches(fp1, otherFp));
    EXPECT_TRUE(FileFingerprint::matches(fp1, fp2));

    // 不同画像摘要应产生不同指纹。
    const Fingerprint fpOther = FileFingerprint::compute(meta, FileFingerprint::digest(other));
    EXPECT_FALSE(FileFingerprint::matches(fp1, fpOther));

    return MINI_TEST_REPORT("test_file_fingerprint");
}
