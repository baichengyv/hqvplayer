#include "xinchuang/dav/DavFormatDetector.hpp"

#include <cerrno>
#include <cstddef>
#include <vector>

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace xc::dav {
namespace {

// 子进程输出归集：只关心退出码与 stdout（codec 名）。
struct ChildOutput {
    bool exited{false};
    int exitCode{-1};
    std::string stdoutText;
};

// 与 src/frame/FrameExtractor.cpp、src/repair/FfmpegRepairer.cpp 一致的子进程模式：
// fork + execv，stdout 走管道读取，stderr 丢弃（探测失败属预期，无需噪声）。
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
    const pid_t childPid = ::fork();
    if (childPid < 0) {
        ::close(outPipe[0]);
        ::close(outPipe[1]);
        return output;
    }
    if (childPid == 0) {
        // 子进程：只继承写端作为 stdout。
        ::close(outPipe[0]);
        ::dup2(outPipe[1], STDOUT_FILENO);
        ::close(outPipe[1]);
        const int nullFd = ::open("/dev/null", O_WRONLY);
        if (nullFd >= 0) {
            ::dup2(nullFd, STDERR_FILENO);
            ::close(nullFd);
        }
        std::vector<std::string> argvStrings = arguments;
        argvStrings.insert(argvStrings.begin(), ffprobePath);
        std::vector<char*> argv;
        argv.reserve(argvStrings.size() + 1);
        for (std::string& item : argvStrings) {
            argv.push_back(const_cast<char*>(item.c_str()));
        }
        argv.push_back(nullptr);
        ::execv(argv[0], argv.data());
        // execv 失败（多为路径不存在），用 127 让父进程识别为失败。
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
    output.exited = WIFEXITED(status);
    output.exitCode = output.exited ? WEXITSTATUS(status) : -1;
    return output;
}

// 去掉首尾空白（含 \r），便于处理 csv 输出。
std::string trimWhitespace(const std::string& text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    const auto isSpace = [](char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r';
    };
    while (begin < end && isSpace(text[begin])) {
        ++begin;
    }
    while (end > begin && isSpace(text[end - 1])) {
        --end;
    }
    return text.substr(begin, end - begin);
}

}  // namespace

bool DavFormatDetector::probeFormat(const std::string& path,
                                    const std::string& ffprobePath,
                                    const std::string& format,
                                    std::string& codecOut) {
    codecOut.clear();
    if (path.empty() || ffprobePath.empty()) {
        return false;
    }

    std::vector<std::string> arguments = {
        "-v",              "error",
        "-select_streams", "v:0",
        "-show_entries",   "stream=codec_name",
        "-of",             "csv=p=0"};
    // 空串表示不强制格式，交给默认解封装器判断。
    if (!format.empty()) {
        arguments.push_back("-f");
        arguments.push_back(format);
    }
    arguments.push_back(path);

    const ChildOutput probe = runFfprobe(ffprobePath, arguments);
    if (!probe.exited || probe.exitCode != 0) {
        return false;
    }

    // csv=p=0 可能输出多行（多视频流），取第一个非空且非 N/A 的行。
    const std::string& text = probe.stdoutText;
    std::size_t lineStart = 0;
    while (lineStart <= text.size()) {
        const std::size_t lineEnd = text.find('\n', lineStart);
        const std::string candidate = trimWhitespace(
            text.substr(lineStart, lineEnd == std::string::npos
                                      ? std::string::npos
                                      : lineEnd - lineStart));
        if (!candidate.empty() && candidate != "N/A" &&
            candidate != "unknown") {
            codecOut = candidate;
            return true;
        }
        if (lineEnd == std::string::npos) {
            break;
        }
        lineStart = lineEnd + 1;
    }
    return false;
}

DavDetectionResult DavFormatDetector::detect(const std::string& path,
                                             const std::string& ffprobePath) const {
    DavDetectionResult result;
    if (path.empty() || ffprobePath.empty()) {
        return result;
    }

    // 候选顺序：默认解封装 -> 传输流 -> 节目流 -> 裸 H.264 -> 裸 H.265。
    static const char* const kCandidateFormats[] = {"", "mpegts", "mpeg", "h264",
                                                    "hevc"};
    for (const char* candidate : kCandidateFormats) {
        const std::string format = candidate;
        std::string codec;
        if (probeFormat(path, ffprobePath, format, codec)) {
            result.detected = true;
            result.format = format;
            result.codec = codec;
            return result;
        }
    }
    return result;
}

}  // namespace xc::dav
