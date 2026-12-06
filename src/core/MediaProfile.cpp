#include "xinchuang/core/MediaProfile.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace xc::core {
namespace {

std::string flag(bool value) { return value ? "1" : "0"; }

// 固定 6 位小数，保证跨架构序列化字节一致（不依赖 std::to_string 的 locale 行为）。
std::string fixedDouble(double value) {
    char buffer[64] = {0};
    std::snprintf(buffer, sizeof(buffer), "%.6f", value);
    return std::string(buffer);
}

std::string lowerCopy(const std::string& input) {
    std::string result = input;
    std::transform(result.begin(), result.end(), result.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return result;
}

}  // namespace

std::string MediaProfile::toDigestString() const {
    // 字段顺序为强约定：新增字段只能追加，禁止重排或删除。
    std::string out;
    out.reserve(320);
    out += "container=" + std::to_string(static_cast<int>(container)) + ";";
    out += "videoCodec=" + std::to_string(static_cast<int>(videoCodec)) + ";";
    out += "audioCodec=" + std::to_string(static_cast<int>(audioCodec)) + ";";
    out += "width=" + std::to_string(width) + ";";
    out += "height=" + std::to_string(height) + ";";
    out += "frameRate=" + fixedDouble(frameRate) + ";";
    out += "hasFrameRateMeta=" + flag(hasFrameRateMeta) + ";";
    out += "hasIndex=" + flag(hasIndex) + ";";
    out += "seekable=" + flag(seekable) + ";";
    out += "tsMonotonic=" + flag(timestamp.monotonic) + ";";
    out += "tsNegativeStart=" + flag(timestamp.negativeStart) + ";";
    out += "tsHasJumps=" + flag(timestamp.hasJumps) + ";";
    out += "tsAuthoritative=" + flag(timestamp.authoritative) + ";";
    out += "durationKnown=" + flag(durationKnown) + ";";
    out += "durationSec=" + fixedDouble(durationSec) + ";";
    out += "hasAudio=" + flag(hasAudio) + ";";
    out += "truncated=" + flag(truncated) + ";";
    out += "fileSizeBytes=" + std::to_string(fileSizeBytes) + ";";
    out += "extension=" + extension + ";";
    out += "probeSucceeded=" + flag(probeSucceeded) + ";";
    return out;
}

MediaProfile MediaProfile::guessByExtension(const std::string& ext, Bytes size) {
    MediaProfile profile;
    profile.extension = ext;
    profile.fileSizeBytes = size;
    profile.probeSucceeded = false;
    profile.timestamp.authoritative = false;  // 降级猜测不可信，需走宽松策略

    const std::string lower = lowerCopy(ext);
    if (lower == ".mp4") {
        profile.container = Container::Mp4;
        profile.hasIndex = true;
        profile.seekable = true;
    } else if (lower == ".mov") {
        profile.container = Container::Mov;
        profile.hasIndex = true;
        profile.seekable = true;
    } else if (lower == ".mkv") {
        profile.container = Container::Mkv;
        profile.hasIndex = true;
        profile.seekable = true;
    } else if (lower == ".avi") {
        profile.container = Container::Avi;
        profile.hasIndex = true;
        profile.seekable = true;
    } else if (lower == ".ts") {
        profile.container = Container::Ts;
        profile.hasIndex = true;
    } else if (lower == ".m2ts" || lower == ".mts") {
        profile.container = Container::M2ts;
        profile.hasIndex = true;
    } else if (lower == ".h264" || lower == ".264") {
        profile.container = Container::EsH264;
        profile.videoCodec = VideoCodec::H264;
        profile.hasIndex = false;
        profile.seekable = false;
    } else if (lower == ".h265" || lower == ".265" || lower == ".hevc") {
        profile.container = Container::EsH265;
        profile.videoCodec = VideoCodec::H2658Bit;
        profile.hasIndex = false;
        profile.seekable = false;
    }
    return profile;
}

bool MediaProfile::isRawEs(Container c) noexcept {
    return c == Container::EsH264 || c == Container::EsH265;
}

}  // namespace xc::core
