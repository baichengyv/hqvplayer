#pragma once

#include <string>

namespace xc::frame {

struct ExtractResult {
    bool success{false};
    std::string message;
    int frameCount{0};
};

struct SnapshotRequest {
    std::string sourcePath;
    std::string outputPath;   // 单帧 PNG 输出文件
    std::string ffmpegPath;   // 包内 ffmpeg 路径
    double timeSec{0.0};      // 抽取时间点；<0 表示由调用方先取当前位置
};

struct BatchRequest {
    std::string sourcePath;
    std::string outputDir;    // 批量输出目录（须已存在）
    std::string ffmpegPath;
    double startSec{0.0};     // 起始时间
    double durationSec{0.0};  // 时长；<=0 表示抽到结尾
    double fps{1.0};          // 每秒抽帧数，>0
    std::string prefix{"frame_"};
};

// 基于包内 ffmpeg 子进程的抽帧器：单帧截图 + 区间批量抽帧。
// 独立模块，不改动探测/修复/播放核心算法。
class FrameExtractor {
public:
    ExtractResult snapshot(const SnapshotRequest& request) const;
    ExtractResult batch(const BatchRequest& request) const;
};

}  // namespace xc::frame
