#include "xinchuang/video/MediaStreamProbe.hpp"

#include <cerrno>
#include <cstdlib>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include "xinchuang/video/ChildProcessEnv.hpp"

namespace xc::video {
namespace {

// 子进程输出归集：只关心退出码与 stdout。
struct ChildOutput {
    bool exited{false};
    int exitCode{-1};
    std::string stdoutText;
};

// 与 src/dav/DavFormatDetector.cpp、src/repair/FfmpegRepairer.cpp 一致的子进程范式：
// fork + execve（环境变量在父进程预先构造，子进程内不做内存分配），
// stdout 走管道，stderr 丢弃（探测失败属预期，无需噪声）。
ChildOutput runFfprobe(const std::string& ffprobePath,
                       const std::vector<std::string>& arguments) {
    ChildOutput output;
    if (ffprobePath.empty()) {
        return output;
    }
    int outPipe[2] = {-1, -1};
    if (::pipe(outPipe) != 0) {
        return output;
    }
    std::vector<std::string> argvStrings = arguments;
    argvStrings.insert(argvStrings.begin(), ffprobePath);
    std::vector<char*> argv;
    argv.reserve(argvStrings.size() + 1);
    for (std::string& item : argvStrings) {
        argv.push_back(const_cast<char*>(item.c_str()));
    }
    argv.push_back(nullptr);
    ChildProcessEnv environment(ffprobePath);

    const pid_t childPid = ::fork();
    if (childPid < 0) {
        ::close(outPipe[0]);
        ::close(outPipe[1]);
        return output;
    }
    if (childPid == 0) {
        ::close(outPipe[0]);
        ::dup2(outPipe[1], STDOUT_FILENO);
        ::close(outPipe[1]);
        const int nullFd = ::open("/dev/null", O_WRONLY);
        if (nullFd >= 0) {
            ::dup2(nullFd, STDERR_FILENO);
            ::close(nullFd);
        }
        ::execve(argv[0], argv.data(), environment.data());
        ::_exit(127);
    }

    ::close(outPipe[1]);
    char buffer[512] = {0};
    while (true) {
        const ssize_t bytes = ::read(outPipe[0], buffer, sizeof(buffer) - 1);
        if (bytes > 0) {
            buffer[bytes] = '\0';
            output.stdoutText.append(buffer, static_cast<std::size_t>(bytes));
            continue;
        }
        if (bytes < 0 && errno == EINTR) {
            continue;
        }
        break;
    }
    ::close(outPipe[0]);

    int status = 0;
    while (::waitpid(childPid, &status, 0) < 0 && errno == EINTR) {
    }
    output.exited = WIFEXITED(status) != 0;
    output.exitCode = output.exited ? WEXITSTATUS(status) : -1;
    return output;
}

std::vector<std::string> splitCsv(const std::string& line) {
    std::vector<std::string> fields;
    std::string current;
    for (const char raw : line) {
        if (raw == ',') {
            fields.push_back(current);
            current.clear();
            continue;
        }
        current.push_back(raw);
    }
    fields.push_back(current);
    return fields;
}

std::string trimmed(const std::string& text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    const auto isSpace = [](char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    };
    while (begin < end && isSpace(text[begin])) {
        ++begin;
    }
    while (end > begin && isSpace(text[end - 1])) {
        --end;
    }
    return text.substr(begin, end - begin);
}

// 解析 "25/1" 这类帧率分数；失败返回 0。
double parseFrameRate(const std::string& text) {
    const std::string value = trimmed(text);
    if (value.empty() || value == "0/0" || value == "N/A") {
        return 0.0;
    }
    const std::size_t slash = value.find('/');
    if (slash == std::string::npos) {
        const double numeric = std::atof(value.c_str());
        return numeric > 0.0 ? numeric : 0.0;
    }
    const double numerator = std::atof(value.substr(0, slash).c_str());
    const double denominator = std::atof(value.substr(slash + 1).c_str());
    if (numerator <= 0.0 || denominator <= 0.0) {
        return 0.0;
    }
    const double rate = numerator / denominator;
    return rate > 0.0 ? rate : 0.0;
}

int parsePositiveInt(const std::string& text) {
    const std::string value = trimmed(text);
    if (value.empty() || value == "N/A") {
        return 0;
    }
    const long numeric = std::strtol(value.c_str(), nullptr, 10);
    return numeric > 0 ? static_cast<int>(numeric) : 0;
}

}  // namespace

MediaStreamInfo probeMediaStreams(const std::string& ffprobePath,
                                  const std::string& mediaPath) {
    MediaStreamInfo info;
    if (ffprobePath.empty() || mediaPath.empty()) {
        return info;
    }
    const std::vector<std::string> arguments = {
        "-v",            "error",
        "-show_entries", "stream=codec_type,width,height,r_frame_rate",
        "-of",           "csv=p=0",
        mediaPath};
    const ChildOutput probe = runFfprobe(ffprobePath, arguments);
    if (!probe.exited || probe.exitCode != 0) {
        return info;  // probed=false，调用方按保守值兜底
    }
    info.probed = true;
    info.hasAudio = false;

    std::size_t lineStart = 0;
    while (lineStart <= probe.stdoutText.size()) {
        const std::size_t lineEnd = probe.stdoutText.find('\n', lineStart);
        const std::string line = trimmed(probe.stdoutText.substr(
            lineStart, lineEnd == std::string::npos
                           ? std::string::npos
                           : lineEnd - lineStart));
        if (!line.empty()) {
            // csv 列顺序与 -show_entries 一致：codec_type,width,height,r_frame_rate
            const std::vector<std::string> fields = splitCsv(line);
            if (!fields.empty()) {
                const std::string type = trimmed(fields[0]);
                if (type == "video") {
                    // 多视频轨时取第一条有效尺寸（监控导出可能有封面轨）。
                    if (info.width <= 0 && fields.size() >= 3) {
                        const int width = parsePositiveInt(fields[1]);
                        const int height = parsePositiveInt(fields[2]);
                        if (width > 0 && height > 0) {
                            info.width = width;
                            info.height = height;
                            if (fields.size() >= 4) {
                                info.frameRate = parseFrameRate(fields[3]);
                            }
                        }
                    }
                } else if (type == "audio") {
                    info.hasAudio = true;
                }
            }
        }
        if (lineEnd == std::string::npos) {
            break;
        }
        lineStart = lineEnd + 1;
    }
    return info;
}

}  // namespace xc::video
