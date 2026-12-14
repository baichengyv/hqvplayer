#pragma once

#include <string>
#include <vector>

namespace xc::core {

// 一行歌词：时间戳（秒）+ 文本。
struct LrcLine {
    double timeSec{0.0};
    std::string text;
};

// 轻量 LRC 解析器：支持 [mm:ss.xx] / [mm:ss.xxx] / [mm:ss] 时间戳、
// 一行多标签、[offset:] 毫秒偏移（可正可负），忽略 ID3 标签与元数据行。
// 纯逻辑、无外部依赖，供 UI 层把同名 .lrc 渲染为同步歌词。
class LrcParser {
public:
    // 解析文本内容，返回按时间升序排列的有效歌词行。
    static std::vector<LrcLine> parse(const std::string& content);

    // 返回 timeSec 处应显示的行下标；无匹配返回 -1。
    // 语义：命中最后一个 timeSec <= 当前时间的行。
    static int indexAt(const std::vector<LrcLine>& lines, double timeSec);
};

}  // namespace xc::core
