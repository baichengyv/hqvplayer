#pragma once

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string>

namespace xc::core {

// 媒体类型：用于 UI 层对本地文件做分类过滤（新增模块，不改动核心算法）。
enum class MediaType { None, Video, Audio };

namespace detail {

inline std::string lowerExtension(const std::string& path) {
    const std::size_t dot = path.find_last_of('.');
    const std::size_t slash = path.find_last_of("/\\");
    if (dot == std::string::npos ||
        (slash != std::string::npos && dot < slash)) {
        return std::string();
    }
    std::string ext = path.substr(dot);
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return ext;
}

inline bool contains(const char* const* items, std::size_t count,
                     const std::string& value) {
    for (std::size_t i = 0; i < count; ++i) {
        if (value == items[i]) {
            return true;
        }
    }
    return false;
}

}  // namespace detail

// 音频后缀（含监控设备常见导出格式）。
inline bool isAudioExtension(const std::string& ext) {
    static const char* const kAudio[] = {
        ".mp3",  ".wav",  ".flac", ".aac",  ".m4a",  ".ogg",
        ".oga",  ".opus", ".wma",  ".ape",  ".mp2",  ".aiff",
        ".aif",  ".alac", ".amr",  ".mid",  ".midi"};
    return detail::contains(kAudio, sizeof(kAudio) / sizeof(kAudio[0]), ext);
}

inline bool isVideoExtension(const std::string& ext) {
    static const char* const kVideo[] = {
        ".mp4",  ".mkv",  ".avi",  ".mov",  ".ts",   ".flv",
        ".webm", ".m4v",  ".wmv",  ".mpg",  ".mpeg", ".m2ts",
        ".mts",  ".h264", ".h265", ".hevc", ".3gp",  ".vob",
        // 监控导出格式：大华 .dav（多为 MPEG-TS/PS 或裸流，播放时由
        // DavFormatDetector 探测真实封装后强制对应解封装器）。
        ".dav"};
    return detail::contains(kVideo, sizeof(kVideo) / sizeof(kVideo[0]), ext);
}

inline MediaType mediaTypeOf(const std::string& path) {
    const std::string ext = detail::lowerExtension(path);
    if (isAudioExtension(ext)) {
        return MediaType::Audio;
    }
    if (isVideoExtension(ext)) {
        return MediaType::Video;
    }
    return MediaType::None;
}

inline bool isAudioFile(const std::string& path) {
    return mediaTypeOf(path) == MediaType::Audio;
}

inline bool isVideoFile(const std::string& path) {
    return mediaTypeOf(path) == MediaType::Video;
}

inline bool isMediaFile(const std::string& path) {
    return mediaTypeOf(path) != MediaType::None;
}

// 供 QFileDialog 使用的过滤器文本。
inline const char* mediaFileFilter() {
    return "媒体文件 (*.mp4 *.mkv *.avi *.mov *.ts *.flv *.webm *.m4v *.wmv "
           "*.mpg *.mpeg *.m2ts *.mts *.dav *.mp3 *.wav *.flac *.aac *.m4a "
           "*.ogg *.opus *.wma *.ape *.mp2 *.aiff *.alac);;"
           "视频文件 (*.mp4 *.mkv *.avi *.mov *.ts *.flv *.webm *.m4v *.wmv "
           "*.mpg *.mpeg *.dav);;"
           "音频文件 (*.mp3 *.wav *.flac *.aac *.m4a *.ogg *.opus *.wma *.ape "
           "*.mp2 *.aiff *.alac);;"
           "所有文件 (*)";
}

}  // namespace xc::core
