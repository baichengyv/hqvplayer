#include "xinchuang/core/FileFingerprint.hpp"

namespace xc::core {
namespace {

// FNV-1a 64 位：跨架构确定性，禁用 std::hash。
constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;
// 第二路哈希种子（黄金比例常数），用于拼出 128 位 / 32 位十六进制完整指纹。
constexpr std::uint64_t kSecondSeed = 0x9E3779B97F4A7C15ULL;

std::string toHex16(std::uint64_t value) {
    static const char kDigits[] = "0123456789abcdef";
    std::string out(16, '0');
    for (int i = 15; i >= 0; --i) {
        out[static_cast<std::size_t>(i)] = kDigits[value & 0x0FULL];
        value >>= 4;
    }
    return out;
}

class FnvHasher {
public:
    explicit FnvHasher(std::uint64_t secondSeed) : h1_(kFnvOffsetBasis), h2_(secondSeed) {}

    void mix(std::uint64_t value) {
        h1_ ^= value;
        h1_ *= kFnvPrime;
        h2_ ^= value;
        h2_ *= kFnvPrime;
    }

    void mix(const std::string& text) {
        for (unsigned char c : text) {
            mix(static_cast<std::uint64_t>(c));
        }
    }

    std::string firstHex() const { return toHex16(h1_); }
    std::string hex() const { return toHex16(h1_) + toHex16(h2_); }

private:
    std::uint64_t h1_;
    std::uint64_t h2_;
};

}  // namespace

ProfileDigest FileFingerprint::digest(const MediaProfile& profile) {
    FnvHasher hasher(kFnvOffsetBasis);
    hasher.mix(profile.toDigestString());
    // 画像摘要只取第一路 64 位，即 16 位十六进制。
    return ProfileDigest{hasher.firstHex()};
}

Fingerprint FileFingerprint::compute(const FileMeta& meta,
                                     const ProfileDigest& digest) {
    FnvHasher hasher(kSecondSeed);
    hasher.mix(std::to_string(meta.size));
    hasher.mix(meta.mtimeNs);
    hasher.mix(meta.inode);
    hasher.mix(meta.path);
    hasher.mix(digest.value);
    return Fingerprint{hasher.hex()};
}

bool FileFingerprint::matches(const Fingerprint& a, const Fingerprint& b) noexcept {
    return a.value == b.value;
}

bool FileFingerprint::metaMatches(const FileMeta& cached,
                                  const FileMeta& now) noexcept {
    return cached.size == now.size && cached.mtimeNs == now.mtimeNs &&
           cached.inode == now.inode;
}

}  // namespace xc::core
