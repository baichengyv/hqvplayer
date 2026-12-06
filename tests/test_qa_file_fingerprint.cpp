#include <string>

#include "mini_test.hpp"
#include "xinchuang/core/FileFingerprint.hpp"

// QA 补充测试：与 test_file_fingerprint.cpp 不重复。
// 关注点：size/mtime/inode 三维度分别扰动、重复计算稳定性、
//        模块零 I/O（用不存在的路径作为运行时证据）、metaMatches 的三项全等语义。
int main() {
    using namespace xc::core;

    MediaProfile profile;
    profile.container = Container::Mp4;
    profile.videoCodec = VideoCodec::H264;
    profile.frameRate = 25.0;
    profile.hasIndex = true;
    const ProfileDigest digest = FileFingerprint::digest(profile);

    FileMeta base;
    base.size = 1000;
    base.mtimeNs = 1700000000000000000ULL;
    base.inode = 42;
    base.path = "/nvr/clip.mp4";
    const Fingerprint fpBase = FileFingerprint::compute(base, digest);

    // --- 1. 相同画像下，size/mtime/inode 任一不同都必须产生不同指纹 ---
    FileMeta changed = base;
    changed.size += 1;
    EXPECT_NE(FileFingerprint::compute(changed, digest).value, fpBase.value);

    changed = base;
    changed.mtimeNs += 1;
    EXPECT_NE(FileFingerprint::compute(changed, digest).value, fpBase.value);

    changed = base;
    changed.inode += 1;
    EXPECT_NE(FileFingerprint::compute(changed, digest).value, fpBase.value);

    changed = base;
    changed.size += 7;
    changed.mtimeNs += 13;
    changed.inode += 19;
    EXPECT_NE(FileFingerprint::compute(changed, digest).value, fpBase.value);

    // --- 2. 同一输入多次计算稳定（100 次） ---
    bool computeStable = true;
    bool digestStable = true;
    for (int i = 0; i < 100; ++i) {
        if (FileFingerprint::compute(base, digest).value != fpBase.value) {
            computeStable = false;
        }
        if (FileFingerprint::digest(profile).value != digest.value) {
            digestStable = false;
        }
    }
    EXPECT_TRUE(computeStable);
    EXPECT_TRUE(digestStable);

    // --- 3. 零 I/O 证据：指向根本不存在的路径仍可正常计算，且稳定 ---
    FileMeta ghost = base;
    ghost.path = "/__qa__/this/path/does/not/exist/clip.mp4";
    const Fingerprint fpGhost = FileFingerprint::compute(ghost, digest);
    EXPECT_EQ(fpGhost.value.size(), static_cast<std::size_t>(32));
    EXPECT_EQ(fpGhost.value, FileFingerprint::compute(ghost, digest).value);

    // --- 4. 指纹与画像摘要的字符集合必须是 0-9a-f ---
    bool fpHexOnly = true;
    for (char c : fpBase.value) {
        const bool isHex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        if (!isHex) {
            fpHexOnly = false;
        }
    }
    EXPECT_TRUE(fpHexOnly);
    bool digestHexOnly = true;
    for (char c : digest.value) {
        const bool isHex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        if (!isHex) {
            digestHexOnly = false;
        }
    }
    EXPECT_TRUE(digestHexOnly);

    // --- 5. metaMatches 忽略 path，但要求 size/mtime/inode 三项全等 ---
    FileMeta sameMetaDiffPath = base;
    sameMetaDiffPath.path = "/another/directory/clip.mp4";
    EXPECT_TRUE(FileFingerprint::metaMatches(base, sameMetaDiffPath));

    changed = base;
    changed.mtimeNs += 1;
    EXPECT_FALSE(FileFingerprint::metaMatches(base, changed));

    changed = base;
    changed.inode += 1;
    EXPECT_FALSE(FileFingerprint::metaMatches(base, changed));

    // --- 6. matches 对空指纹与合法指纹的区分 ---
    EXPECT_FALSE(FileFingerprint::matches(Fingerprint{}, fpBase));
    EXPECT_TRUE(FileFingerprint::matches(Fingerprint{}, Fingerprint{}));

    return MINI_TEST_REPORT("test_qa_file_fingerprint");
}
