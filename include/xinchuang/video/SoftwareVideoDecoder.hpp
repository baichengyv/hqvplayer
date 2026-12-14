#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "xinchuang/core/Types.hpp"
#include "xinchuang/video/VideoFrame.hpp"

namespace xc::video {

// 解码器生命周期状态。EndOfStream 表示自然播完（可继续显示最后一帧）。
enum class DecoderState {
    Idle = 0,
    Running,
    EndOfStream,
    Failed
};

// 启动参数。
struct DecoderConfig {
    // 随包 ffmpeg 路径（AppConfig::ffmpegPath，可被 XC_FFMPEG 覆盖）。
    std::string ffmpegPath;
    // 待解码媒体。DAV 场景下这是重封装后的 MKV 代理，不是原始 .dav。
    std::string mediaPath;
    // 帧尺寸：必须与 ffmpeg 输出一致（取自 mpv 的 width/height 属性）。
    int width{0};
    int height{0};
    // 标称帧率：帧序号 -> pts 的换算基准；非法值按 25 处理。
    double frameRate{25.0};
    // 起始时间（秒）：作为 ffmpeg -ss 的输入，帧 pts 以它为基准累加。
    double startSec{0.0};
    // 队列上限：达到上限后解码线程阻塞，形成对 ffmpeg 的背压。
    std::size_t maxQueuedFrames{6};
};

// 软件视频解码器：以子进程方式驱动随包 ffmpeg，把视频解码成裸 rgb32 帧流。
//
// 设计要点：
//   * 只解视频（-an -sn -dn），音频与时钟全部交给 mpv，避免重复解码音频；
//   * 输出管道 + 有限队列 + 背压，天然按消费速度节流，不做 -re 限速；
//   * 帧 pts = startSec + 帧序号 / frameRate（ffmpeg 输入侧 -ss 精确定位后
//     输出时间戳从 0 开始）；
//   * 消费者（UI 线程）用 takeFrame 按"目标时间"取最新一帧，落后过多的帧直接丢弃，
//     从而实现"丢帧保同步"。
class SoftwareVideoDecoder {
public:
    SoftwareVideoDecoder();
    ~SoftwareVideoDecoder();

    SoftwareVideoDecoder(const SoftwareVideoDecoder&) = delete;
    SoftwareVideoDecoder& operator=(const SoftwareVideoDecoder&) = delete;

    // 启动解码（fork + execv 随包 ffmpeg）。同一下实例重复调用前需先 stop()。
    xc::core::Result<void> start(const DecoderConfig& config);

    // 停止解码：杀掉子进程、回收队列与线程（幂等，可在任意线程调用）。
    void stop();

    // 取"目标时间之前最新的一帧"。
    //   targetSec      : 目标显示时间（通常是 mpv time-pos）。
    //   staleTolSec    : 允许的陈旧上限；被判为陈旧的帧计入丢帧统计（仍会返回，
    //                    因为队列里它是能拿到的最新帧）。
    //   out            : 命中时写入该帧（像素为零拷贝共享）。
    // 返回 true 表示取到了新帧。
    bool takeFrame(double targetSec, double staleTolSec, VideoFrame* out);

    DecoderState state() const noexcept;
    // 最近一次失败原因（中文可读）。
    std::string lastError() const;
    // 已解码帧数 / 因落后被丢弃的帧数（用于状态栏与自测）。
    std::uint64_t decodedFrames() const noexcept;
    std::uint64_t droppedFrames() const noexcept;
    // 子进程退出码（自然结束时用于日志；未退出为 -1）。
    int childExitCode() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace xc::video
