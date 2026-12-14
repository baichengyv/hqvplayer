#pragma once

#include <string>

namespace xc::video {

// 媒体流参数（软件渲染后端用）。
// 为什么不用 mpv 的属性拿尺寸：软件后端下 mpv 被设为 vid=no（只解音频），
// 它根本不解视频轨，width/height 会一直是 0。因此尺寸与帧率必须由 ffprobe 给。
struct MediaStreamInfo {
    // 视频轨尺寸；无视频轨为 0。
    int width{0};
    int height{0};
    // 标称帧率；解析失败或无视频轨为 0（调用方兜底 25）。
    double frameRate{0.0};
    // 是否含音频轨。探测失败时保守取 true。
    bool hasAudio{true};
    // 探测本身是否成功（false 表示参数缺失或 ffprobe 执行失败）。
    bool probed{false};
};

// 用随包 ffprobe 一次性取回视频尺寸 / 帧率 / 有无音频（纯 POSIX 子进程，
// 不依赖 libav 头文件）。单次调用代替"分别探测音频与尺寸"，打开媒体只多一次
// ~40ms 的子进程开销。
MediaStreamInfo probeMediaStreams(const std::string& ffprobePath,
                                  const std::string& mediaPath);

}  // namespace xc::video
