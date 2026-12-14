#pragma once

#include <string>

namespace xc::dav {

// 大华 NVR/DVR 专有封装（.dav）的流参数。字段来自块头扩展区（ext），
// 语义与 FFmpeg libavformat/dhav.c 的 parse_ext() 保持一致。
struct DavStreamInfo {
    bool valid{false};
    // 裸流喂给 ffmpeg 时使用的输入格式（-f 值），如 "h264"/"hevc"。
    std::string videoFormat;
    int width{0};
    int height{0};
    int frameRate{0};
    // 音频输入格式（-f 值），如 "alaw"/"mulaw"/"s16le"；空表示无音频。
    std::string audioFormat;
    int audioChannels{0};
    int sampleRate{0};
    double durationSec{0.0};
    int videoFrames{0};
    int audioBlocks{0};
    std::string error;
};

// 按文件头判定是否为大华专有封装：
//   "DAHUA" + 0x400 字节文件头，或直接以 "DHAV" 块开头。
// 只读前 5 字节，不解析内容，可安全用于打开前的快速分流。
bool isDahuaDav(const std::string& path);

// 把大华专有 .dav 解封装为裸流后重封装成 Matroska（音视频均 copy，不重编码）。
//   sourcePath : 原始 .dav
//   ffmpegPath : 随包 ffmpeg（仅用于重封装，不做解码）
//   outputPath : 输出 .mkv（由调用方决定缓存路径）
//   infoOut    : 可选，回填探测到的流参数
//   errorOut   : 可选，失败原因（含 ffmpeg stderr 尾部）
// 返回 true 表示 outputPath 可用。
bool remuxToMatroska(const std::string& sourcePath, const std::string& ffmpegPath,
                     const std::string& outputPath, DavStreamInfo* infoOut,
                     std::string* errorOut);

}  // namespace xc::dav
