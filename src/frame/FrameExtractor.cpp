#include "xinchuang/frame/FrameExtractor.hpp"

#include <cerrno>
#include <cstdio>
#include <string>
#include <vector>

#include <dirent.h>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

namespace xc::frame {
namespace {

struct RunResult {
    bool success{false};
    std::string errorOutput;
};

// 与 FfmpegRepairer 一致的子进程模式：fork + execvp，捕获 stderr 定位失败原因。
RunResult runFfmpeg(const std::string& ffmpegPath,
                    const std::vector<std::string>& arguments) {
    int pipeFds[2] = {-1, -1};
    if (::pipe(pipeFds) != 0) {
        return RunResult{false, "无法创建日志管道"};
    }
    const pid_t childPid = ::fork();
    if (childPid < 0) {
        ::close(pipeFds[0]);
        ::close(pipeFds[1]);
        return RunResult{false, "无法 fork 子进程"};
    }
    if (childPid == 0) {
        ::setpriority(PRIO_PROCESS, 0, 5);
        ::close(pipeFds[0]);
        ::dup2(pipeFds[1], STDERR_FILENO);
        ::close(pipeFds[1]);
        const int nullFd = ::open("/dev/null", O_WRONLY);
        if (nullFd >= 0) {
            ::dup2(nullFd, STDOUT_FILENO);
            ::close(nullFd);
        }
        std::vector<std::string> args = arguments;
        args.insert(args.begin(), ffmpegPath);
        std::vector<char*> argv;
        argv.reserve(args.size() + 1);
        for (std::string& arg : args) {
            argv.push_back(const_cast<char*>(arg.c_str()));
        }
        argv.push_back(nullptr);
        ::execvp(argv[0], argv.data());
        ::_exit(127);
    }

    ::close(pipeFds[1]);
    std::string errorOutput;
    char buffer[2048] = {0};
    while (true) {
        const ssize_t bytes = ::read(pipeFds[0], buffer, sizeof(buffer));
        if (bytes > 0) {
            errorOutput.append(buffer, static_cast<std::size_t>(bytes));
            continue;
        }
        if (bytes < 0 && errno == EINTR) {
            continue;
        }
        break;
    }
    ::close(pipeFds[0]);

    int status = 0;
    while (::waitpid(childPid, &status, 0) < 0 && errno == EINTR) {
    }
    const bool success = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    return RunResult{success, errorOutput};
}

std::string trimTail(const std::string& text) {
    std::string result = text;
    while (!result.empty() && (result.back() == '\n' || result.back() == '\r')) {
        result.pop_back();
    }
    return result;
}

int countFrames(const std::string& directory, const std::string& prefix) {
    DIR* dir = ::opendir(directory.c_str());
    if (dir == nullptr) {
        return 0;
    }
    int count = 0;
    while (struct dirent* entry = ::readdir(dir)) {
        const std::string name = entry->d_name;
        if (name.compare(0, prefix.size(), prefix) == 0 &&
            name.size() > prefix.size() &&
            name.compare(name.size() - 4, 4, ".png") == 0) {
            ++count;
        }
    }
    ::closedir(dir);
    return count;
}

std::string fixed(double value) {
    char buffer[64] = {0};
    std::snprintf(buffer, sizeof(buffer), "%.3f", value);
    return std::string(buffer);
}

}  // namespace

ExtractResult FrameExtractor::snapshot(const SnapshotRequest& request) const {
    if (request.sourcePath.empty() || request.outputPath.empty() ||
        request.ffmpegPath.empty()) {
        return ExtractResult{false, "抽帧参数不完整", 0};
    }
    // -ss 放在 -i 之前为输入定位（快），单帧定位足够精确；-frames:v 1 只取一帧。
    const std::vector<std::string> args = {
        "-y", "-hide_banner", "-loglevel", "error",
        "-ss", fixed(request.timeSec < 0.0 ? 0.0 : request.timeSec),
        "-i", request.sourcePath,
        "-frames:v", "1", "-c:v", "png",
        request.outputPath};
    const RunResult run = runFfmpeg(request.ffmpegPath, args);
    if (!run.success) {
        const std::string message = trimTail(run.errorOutput);
        return ExtractResult{false,
                             message.empty() ? "单帧截图失败" : message, 0};
    }
    return ExtractResult{true, "单帧截图完成", 1};
}

ExtractResult FrameExtractor::batch(const BatchRequest& request) const {
    if (request.sourcePath.empty() || request.outputDir.empty() ||
        request.ffmpegPath.empty() || request.fps <= 0.0) {
        return ExtractResult{false, "批量抽帧参数不完整或帧率非法", 0};
    }
    const std::string pattern = request.outputDir + "/" + request.prefix + "%05d.png";
    std::vector<std::string> args = {
        "-y", "-hide_banner", "-loglevel", "error",
        "-ss", fixed(request.startSec < 0.0 ? 0.0 : request.startSec),
        "-i", request.sourcePath};
    if (request.durationSec > 0.0) {
        args.push_back("-t");
        args.push_back(fixed(request.durationSec));
    }
    args.push_back("-vf");
    args.push_back("fps=" + fixed(request.fps));
    args.push_back("-c:v");
    args.push_back("png");
    args.push_back(pattern);

    const RunResult run = runFfmpeg(request.ffmpegPath, args);
    if (!run.success) {
        const std::string message = trimTail(run.errorOutput);
        return ExtractResult{false,
                             message.empty() ? "批量抽帧失败" : message, 0};
    }
    const int frames = countFrames(request.outputDir, request.prefix);
    return ExtractResult{true, "批量抽帧完成", frames};
}

}  // namespace xc::frame
