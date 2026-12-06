#pragma once

#include <cstdint>
#include <string>

#include "xinchuang/core/MediaProfile.hpp"
#include "xinchuang/core/Types.hpp"

namespace xc::core {

// 由调用方通过 stat 填充；本模块不做任何 I/O。
struct FileMeta {
    Bytes size{0};
    std::uint64_t mtimeNs{0};
    std::uint64_t inode{0};
    std::string path;
};

struct ProfileDigest {
    std::string value;  // 16 位十六进制
};

struct Fingerprint {
    std::string value;  // 32 位十六进制
};

class FileFingerprint {
public:
    static ProfileDigest digest(const MediaProfile& profile);
    static Fingerprint compute(const FileMeta& meta,
                               const ProfileDigest& digest);
    static bool matches(const Fingerprint& a, const Fingerprint& b) noexcept;
    // size + mtime + inode 三项相等，用于缓存快速命中。
    static bool metaMatches(const FileMeta& cached, const FileMeta& now) noexcept;
};

}  // namespace xc::core
