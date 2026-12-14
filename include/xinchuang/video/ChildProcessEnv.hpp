#pragma once

#include <string>
#include <vector>

namespace xc::video {

// 子进程环境变量构造器。
//
// 为什么要专门处理：目标机（离网银河麒麟）上不一定装了系统 ffmpeg 包，
// 随包的 ffmpeg/ffprobe 依赖同包内 lib/ 下的 libav*。随包二进制没有 RUNPATH，
// 只有通过启动脚本注入的 LD_LIBRARY_PATH 才能解析；一旦 HQvPlayer 被以别的方式
// 拉起（例如开发时直接执行二进制、或容器内 `kare run --run_direct` 绕过启动脚本），
// 子进程就会 "error while loading shared libraries: libavdevice.so.57"。
// 这里在 fork 之前（父进程、单线程安全区）把 envp 全部备好：
//   1) 继承当前 environ；
//   2) 把 <可执行文件目录>/../lib（存在时）前插到 LD_LIBRARY_PATH。
// 子进程里只做 execve，不再分配内存（fork 后只允许 async-signal-safe 调用）。
class ChildProcessEnv {
public:
    explicit ChildProcessEnv(const std::string& executablePath);

    // 可直接传给 execve 的 envp（以 nullptr 结尾）。对象需保持存活至 execve 返回。
    char** data() noexcept;

    // 是否真的补写了 LD_LIBRARY_PATH（便于日志与自测确认）。
    bool patched() const noexcept { return patched_; }

    // 计算随包库目录：<exe 所在目录>/../lib。不存在的目录不返回。
    static std::string siblingLibDir(const std::string& executablePath);

private:
    std::vector<std::string> storage_;
    std::vector<char*> pointers_;
    bool patched_{false};
};

}  // namespace xc::video
