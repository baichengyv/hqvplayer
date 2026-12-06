#pragma once

#include <string>

#include "xinchuang/core/Types.hpp"

namespace xc::core {

// 容器类型。末尾预留 P1/P2 值，本轮不填规则表。
enum class Container {
    Mp4,
    Mov,
    Mkv,
    Avi,
    Ts,
    M2ts,
    EsH264,
    EsH265,
    Unknown
};

enum class VideoCodec { H264, H2658Bit, None, Unknown };
enum class AudioCodec { Aac, Mp3, G711, Pcm, None, Unknown };

// 时间戳健康度。authoritative=false 表示探测不可信，需走降级。
struct TimestampHealth {
    bool monotonic{true};
    bool negativeStart{false};
    bool hasJumps{false};
    bool authoritative{true};
};

// 播放画像：由探测结果或扩展名降级猜测产出。
struct MediaProfile {
    Container container{Container::Unknown};
    VideoCodec videoCodec{VideoCodec::Unknown};
    AudioCodec audioCodec{AudioCodec::Unknown};
    int width{0};
    int height{0};
    double frameRate{0.0};
    bool hasFrameRateMeta{false};
    bool hasIndex{false};
    bool seekable{false};
    TimestampHealth timestamp;
    bool durationKnown{false};
    double durationSec{0.0};
    bool hasAudio{false};
    bool truncated{false};
    Bytes fileSizeBytes{0};
    std::string extension;
    bool probeSucceeded{true};

    // 稳定序列化，用于指纹摘要；字段顺序为跨架构强约定。
    std::string toDigestString() const;
    // 按扩展名降级猜测（含点，如 ".h264"），不做 I/O。
    static MediaProfile guessByExtension(const std::string& ext, Bytes size);
    static bool isRawEs(Container c) noexcept;
};

}  // namespace xc::core
