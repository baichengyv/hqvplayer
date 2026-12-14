#include "xinchuang/core/LrcParser.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <utility>

namespace xc::core {
namespace {

// 跳过空白与 BOM。
std::size_t skipSpace(const std::string& line, std::size_t pos) {
    while (pos < line.size()) {
        const unsigned char c = static_cast<unsigned char>(line[pos]);
        if (c == 0xEF && pos + 2 < line.size() &&
            static_cast<unsigned char>(line[pos + 1]) == 0xBB &&
            static_cast<unsigned char>(line[pos + 2]) == 0xBF) {
            pos += 3;
            continue;
        }
        if (std::isspace(c) == 0) {
            break;
        }
        ++pos;
    }
    return pos;
}

bool parseTimeTag(const std::string& tag, double offsetSec, double& outSec) {
    // tag 形如 "01:23.45" / "01:23.456" / "01:23"。
    const std::size_t colon = tag.find(':');
    if (colon == std::string::npos || colon == 0 || colon + 1 >= tag.size()) {
        return false;
    }
    // 分与秒必须是纯数字（秒可带小数点）。
    for (std::size_t i = 0; i < tag.size(); ++i) {
        if (i == colon) {
            continue;
        }
        const unsigned char c = static_cast<unsigned char>(tag[i]);
        if (i > colon && c == '.') {
            continue;
        }
        if (std::isdigit(c) == 0) {
            return false;
        }
    }
    const long minutes = std::strtol(tag.substr(0, colon).c_str(), nullptr, 10);
    const double seconds = std::strtod(tag.substr(colon + 1).c_str(), nullptr);
    const double total = static_cast<double>(minutes) * 60.0 + seconds + offsetSec;
    if (total < 0.0) {
        return false;
    }
    outSec = total;
    return true;
}

bool isMetadataTag(const std::string& tag) {
    // [ar:] [ti:] [al:] [by:] [offset:] 等非时间标签。
    static const char* const kMeta[] = {"ar:",  "ti:", "al:", "by:",
                                        "offset:", "re:", "ve:"};
    for (const char* prefix : kMeta) {
        const std::size_t n = std::string(prefix).size();
        if (tag.size() >= n && tag.compare(0, n, prefix) == 0) {
            return true;
        }
    }
    return false;
}

}  // namespace

std::vector<LrcLine> LrcParser::parse(const std::string& content) {
    // 先扫描 [offset:]（毫秒），official 语义：正值表示歌词整体前移。
    double offsetSec = 0.0;
    std::size_t cursor = 0;
    while (cursor < content.size()) {
        const std::size_t end = content.find('\n', cursor);
        const std::string line = content.substr(
            cursor, end == std::string::npos ? std::string::npos : end - cursor);
        const std::size_t start = skipSpace(line, 0);
        if (start < line.size() && line[start] == '[') {
            const std::size_t close = line.find(']', start + 1);
            if (close != std::string::npos) {
                const std::string tag = line.substr(start + 1, close - start - 1);
                if (tag.compare(0, 7, "offset:") == 0) {
                    offsetSec = std::strtod(tag.substr(7).c_str(), nullptr) / 1000.0;
                }
            }
        }
        if (end == std::string::npos) {
            break;
        }
        cursor = end + 1;
    }

    std::vector<LrcLine> result;
    cursor = 0;
    while (cursor < content.size()) {
        const std::size_t end = content.find('\n', cursor);
        std::string line = content.substr(
            cursor, end == std::string::npos ? std::string::npos : end - cursor);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const std::size_t start = skipSpace(line, 0);
        std::size_t pos = start;
        std::vector<double> times;

        // 收集行首所有连续时间标签。
        while (pos < line.size() && line[pos] == '[') {
            const std::size_t close = line.find(']', pos + 1);
            if (close == std::string::npos) {
                break;
            }
            const std::string tag = line.substr(pos + 1, close - pos - 1);
            if (isMetadataTag(tag)) {
                // 元数据行整行跳过（歌词正文不应出现在元数据标签后）。
                times.clear();
                pos = line.size();
                break;
            }
            double seconds = 0.0;
            if (!parseTimeTag(tag, offsetSec, seconds)) {
                break;
            }
            times.push_back(seconds);
            pos = close + 1;
            while (pos < line.size() &&
                   std::isspace(static_cast<unsigned char>(line[pos])) != 0) {
                ++pos;
            }
        }

        if (!times.empty()) {
            const std::string text = line.substr(pos);
            if (!text.empty()) {
                for (const double seconds : times) {
                    result.push_back(LrcLine{seconds, text});
                }
            }
        }
        if (end == std::string::npos) {
            break;
        }
        cursor = end + 1;
    }

    // 按时间升序，同时间保留首次出现顺序。
    std::stable_sort(result.begin(), result.end(),
                     [](const LrcLine& a, const LrcLine& b) {
                         return a.timeSec < b.timeSec;
                     });
    return result;
}

int LrcParser::indexAt(const std::vector<LrcLine>& lines, double timeSec) {
    if (lines.empty() || timeSec < 0.0) {
        return -1;
    }
    int low = 0;
    int high = static_cast<int>(lines.size()) - 1;
    int answer = -1;
    while (low <= high) {
        const int mid = low + (high - low) / 2;
        if (lines[static_cast<std::size_t>(mid)].timeSec <= timeSec) {
            answer = mid;
            low = mid + 1;
        } else {
            high = mid - 1;
        }
    }
    return answer;
}

}  // namespace xc::core
