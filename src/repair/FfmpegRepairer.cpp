#include "xinchuang/repair/FfmpegRepairer.hpp"

#include <cerrno>
#include <iostream>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

namespace xc::repair {
namespace {

const char* kLogPrefix = "[repair]";

}  // namespace

RepairResult FfmpegRepairer::repair(const RepairRequest& req) {
    if (req.sourcePath.empty() || req.proxyPath.empty() || req.ffmpegPath.empty()) {
        return RepairResult{false, "重封装参数不完整"};
    }

    int pipeFds[2] = {-1, -1};
    if (::pipe(pipeFds) != 0) {
        return RepairResult{false, "无法创建日志管道"};
    }

    const pid_t childPid = ::fork();
    if (childPid < 0) {
        ::close(pipeFds[0]);
        ::close(pipeFds[1]);
        return RepairResult{false, "无法 fork 子进程"};
    }
    if (childPid == 0) {
        ::setpriority(PRIO_PROCESS, 0, req.niceLevel);
        ::close(pipeFds[0]);
        ::dup2(pipeFds[1], STDERR_FILENO);
        ::close(pipeFds[1]);
        const int nullFd = ::open("/dev/null", O_WRONLY);
        if (nullFd >= 0) {
            ::dup2(nullFd, STDOUT_FILENO);
            ::close(nullFd);
        }

        const std::string threads = std::to_string(req.maxThreads);
        std::vector<std::string> arguments = {
            req.ffmpegPath, "-y", "-hide_banner", "-loglevel", "error",
            "-i", req.sourcePath, "-c", "copy", "-movflags", "+faststart",
            "-threads", threads, req.proxyPath};
        std::vector<char*> argv;
        argv.reserve(arguments.size() + 1);
        for (std::string& argument : arguments) {
            argv.push_back(const_cast<char*>(argument.c_str()));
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
        if (bytes <= 0) {
            if (bytes < 0 && errno == EINTR) {
                continue;
            }
            break;
        }
        errorOutput.append(buffer, static_cast<std::size_t>(bytes));
    }
    ::close(pipeFds[0]);

    int status = 0;
    while (::waitpid(childPid, &status, 0) < 0 && errno == EINTR) {
    }

    const bool success = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    if (!errorOutput.empty()) {
        std::cerr << kLogPrefix << " " << errorOutput;
    }
    if (success) {
        return RepairResult{true, "重封装完成"};
    }
    std::cerr << kLogPrefix << " 重封装失败，源：" << req.sourcePath << std::endl;
    return RepairResult{false, errorOutput.empty() ? "重封装失败" : errorOutput};
}

}  // namespace xc::repair
