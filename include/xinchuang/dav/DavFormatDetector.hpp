#pragma once

#include <string>

namespace xc::dav {

// DAV 封装探测结果。
// 注意：大华专有 DAV 头使用 FFmpeg 4.0+ 才引入的 `dhav` 解封装器，
// 随包 FFmpeg 3.4 不具备该解封装器，因此这里只用"可能兼容的 lavf 强制格式"
// 做兜底：很多 .dav 实际是 MPEG-TS / MPEG-PS 或裸 H.264 / H.265 流。
struct DavDetectionResult {
    // 是否探测到可用的解封装方式（false 表示所有候选格式都解析不出视频流）。
    bool detected{false};
    // 需要强制使用的 lavf 解封装格式；空串表示用默认解封装器即可播放。
    std::string format;
    // 探测到的首个视频编码名（如 h264 / hevc），便于状态栏与日志追溯。
    std::string codec;
};

// .dav 文件解封装探测：按候选格式依次调用 ffprobe，取第一个能解析出视频编码的格式。
class DavFormatDetector {
public:
    DavFormatDetector() = default;

    // 探测 path。ffprobePath 为空或 path 不存在时直接返回未探测结果，
    // 由调用方按默认解封装播放兜底（不阻塞首帧）。
    DavDetectionResult detect(const std::string& path,
                              const std::string& ffprobePath) const;

    // 单次探测：format 为空串表示不追加 -f 参数（即默认解封装器）。
    // 成功时通过 codecOut 返回首个视频编码名并返回 true。
    static bool probeFormat(const std::string& path,
                            const std::string& ffprobePath,
                            const std::string& format,
                            std::string& codecOut);
};

}  // namespace xc::dav
