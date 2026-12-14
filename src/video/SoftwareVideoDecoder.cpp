#include "xinchuang/video/SoftwareVideoDecoder.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <utility>

#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include "xinchuang/video/ChildProcessEnv.hpp"

namespace xc::video {
namespace {

// 解码缓冲池上限：队列上限 + 正在显示的一帧 + 余量。
constexpr std::size_t kRetiredBufferCap = 10;
// 等待队列腾挪的轮询粒度：保证 stop() 能在 50ms 内生效。
constexpr int kQueueWaitMs = 50;
// 可信帧率范围，超出视为无效并按 25fps 处理。
constexpr double kMinTrustedFps = 1.0;
constexpr double kMaxTrustedFps = 240.0;

double sanitizeFrameRate(double fps) {
    if (fps < kMinTrustedFps || fps > kMaxTrustedFps) {
        return 25.0;
    }
    return fps;
}

}  // namespace

struct SoftwareVideoDecoder::Impl {
    DecoderConfig cfg;
    int readFd{-1};
    // 子进程 pid 的"杀 + 回收"全部在 childMutex 下完成，避免与读线程重复 waitpid。
    mutable std::mutex childMutex;
    int childPid{-1};
    std::thread reader;
    std::atomic<bool> running{false};
    std::atomic<DecoderState> state{DecoderState::Idle};
    std::atomic<std::uint64_t> decoded{0};
    std::atomic<std::uint64_t> dropped{0};
    std::atomic<int> childExitCode{-1};

    mutable std::mutex mutex;
    std::condition_variable spaceAvailable;
    std::deque<VideoFrame> queue;
    // 已消费但可能仍被 UI 持有的缓冲区；仅当 use_count()==1 时才可复用。
    std::deque<std::shared_ptr<const std::vector<std::uint8_t>>> retired;
    std::size_t frameBytes{0};
    std::string error;

    // 取一块可写缓冲：优先复用引用计数已归一的旧缓冲，否则新分配。
    std::shared_ptr<std::vector<std::uint8_t>> acquireBufferLocked() {
        for (auto it = retired.begin(); it != retired.end(); ++it) {
            if (it->use_count() == 1) {
                auto reusable =
                    std::const_pointer_cast<std::vector<std::uint8_t>>(*it);
                retired.erase(it);
                return reusable;
            }
        }
        return std::make_shared<std::vector<std::uint8_t>>(frameBytes);
    }

    void retireLocked(const std::shared_ptr<const std::vector<std::uint8_t>>& buf) {
        if (buf == nullptr || retired.size() >= kRetiredBufferCap) {
            return;
        }
        retired.push_back(buf);
    }

    void readLoop() {
        const double fps = sanitizeFrameRate(cfg.frameRate);
        std::uint64_t frameIndex = 0;
        while (running.load(std::memory_order_relaxed)) {
            std::shared_ptr<std::vector<std::uint8_t>> buffer;
            {
                std::lock_guard<std::mutex> lock(mutex);
                buffer = acquireBufferLocked();
            }
            std::size_t filled = 0;
            bool readFailed = false;
            while (filled < frameBytes) {
                const ssize_t bytes =
                    ::read(readFd, buffer->data() + filled, frameBytes - filled);
                if (bytes > 0) {
                    filled += static_cast<std::size_t>(bytes);
                    continue;
                }
                if (bytes < 0 && errno == EINTR) {
                    continue;
                }
                readFailed = true;
                break;
            }
            if (readFailed || filled < frameBytes) {
                std::lock_guard<std::mutex> lock(mutex);
                retireLocked(buffer);
                break;
            }

            VideoFrame frame;
            frame.pixels =
                std::static_pointer_cast<const std::vector<std::uint8_t>>(buffer);
            frame.width = cfg.width;
            frame.height = cfg.height;
            frame.bytesPerLine = cfg.width * 4;
            frame.pts = cfg.startSec + static_cast<double>(frameIndex) / fps;
            ++frameIndex;

            {
                std::unique_lock<std::mutex> lock(mutex);
                // 队列满则等待消费（形成对 ffmpeg 的背压），同时响应 stop()。
                while (running.load(std::memory_order_relaxed) &&
                       queue.size() >= cfg.maxQueuedFrames) {
                    spaceAvailable.wait_for(
                        lock, std::chrono::milliseconds(kQueueWaitMs));
                }
                if (!running.load(std::memory_order_relaxed)) {
                    retireLocked(buffer);
                    break;
                }
                queue.push_back(frame);
            }
            decoded.fetch_add(1, std::memory_order_relaxed);
        }

        int status = 0;
        bool reaped = false;
        {
            std::lock_guard<std::mutex> lock(childMutex);
            if (childPid > 0) {
                while (::waitpid(childPid, &status, 0) < 0 && errno == EINTR) {
                }
                childPid = -1;
                reaped = true;
            }
        }
        const bool exited = reaped && WIFEXITED(status) != 0;
        const int exitCode = exited ? WEXITSTATUS(status) : -1;
        childExitCode.store(exitCode);

        const bool stoppedByCaller = !running.exchange(false);
        if (stoppedByCaller) {
            state.store(DecoderState::Idle);
            return;
        }
        // 自然读满退出：ffmpeg 正常收尾（或异常退出）。
        if (!exited || exitCode == 0) {
            state.store(DecoderState::EndOfStream);
            return;
        }
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (error.empty()) {
                error = "随包 ffmpeg 解码进程退出（退出码 " +
                        std::to_string(exitCode) + "）";
            }
        }
        state.store(DecoderState::Failed);
    }
};

SoftwareVideoDecoder::SoftwareVideoDecoder() : impl_(new Impl()) {}

SoftwareVideoDecoder::~SoftwareVideoDecoder() { stop(); }

xc::core::Result<void> SoftwareVideoDecoder::start(const DecoderConfig& config) {
    // 无条件先 stop()：上一轮可能是自然 EOF 结束（线程已退出但仍是 joinable），
    // 直接覆盖 std::thread 会触发 std::terminate。
    stop();
    if (config.ffmpegPath.empty() || config.mediaPath.empty()) {
        return xc::core::Result<void>::fail(xc::core::ResultCode::InvalidArgument,
                                            "解码参数不完整（ffmpeg 路径或媒体路径为空）");
    }
    if (config.width <= 0 || config.height <= 0) {
        return xc::core::Result<void>::fail(xc::core::ResultCode::InvalidArgument,
                                            "解码参数不完整（帧尺寸未知）");
    }

    impl_->cfg = config;
    impl_->frameBytes = static_cast<std::size_t>(config.width) *
                        static_cast<std::size_t>(config.height) * 4U;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->queue.clear();
        impl_->retired.clear();
        impl_->error.clear();
    }
    impl_->decoded.store(0);
    impl_->dropped.store(0);
    impl_->childExitCode.store(-1);

    // ---- 组装 ffmpeg 参数（帧输出到 stdout 管道）----
    const double startSec = config.startSec > 0.001 ? config.startSec : 0.0;
    std::vector<std::string> arguments = {
        config.ffmpegPath,
        "-hide_banner",
        "-v", "error",
        // 不读 stdin：否则 ffmpeg 会抢终端的按键（麒麟桌面下的经典问题）。
        "-nostdin",
        // 关闭 autorotate：保证输出尺寸与 mpv 的 width/height 完全一致。
        "-noautorotate",
    };
    if (startSec > 0.0) {
        char seekText[32] = {0};
        std::snprintf(seekText, sizeof(seekText), "%.3f", startSec);
        arguments.push_back("-ss");
        arguments.push_back(seekText);
    }
    arguments.push_back("-i");
    arguments.push_back(config.mediaPath);
    arguments.push_back("-map");
    arguments.push_back("0:v:0");
    arguments.push_back("-an");
    arguments.push_back("-sn");
    arguments.push_back("-dn");
    arguments.push_back("-f");
    arguments.push_back("rawvideo");
    arguments.push_back("-pix_fmt");
    // 小端机上 rgb32 即 BGRA/BGRX，直接对应 QImage::Format_RGB32。
    arguments.push_back("rgb32");
    arguments.push_back("-");

    std::vector<char*> argv;
    argv.reserve(arguments.size() + 1);
    for (std::string& item : arguments) {
        argv.push_back(const_cast<char*>(item.c_str()));
    }
    argv.push_back(nullptr);
    // envp 在父进程内构造完毕，子进程只做 execve（fork 后不做内存分配）。
    ChildProcessEnv environment(config.ffmpegPath);

    int framePipe[2] = {-1, -1};
    if (::pipe(framePipe) != 0) {
        return xc::core::Result<void>::fail(xc::core::ResultCode::Failed,
                                            "无法创建解码管道");
    }
    const pid_t childPid = ::fork();
    if (childPid < 0) {
        ::close(framePipe[0]);
        ::close(framePipe[1]);
        return xc::core::Result<void>::fail(xc::core::ResultCode::Failed,
                                            "无法 fork 解码子进程");
    }
    if (childPid == 0) {
        // 子进程：写端接管 stdout，stderr 丢到 /dev/null 避免污染桌面终端。
        ::close(framePipe[0]);
        ::dup2(framePipe[1], STDOUT_FILENO);
        ::close(framePipe[1]);
        const int nullFd = ::open("/dev/null", O_WRONLY);
        if (nullFd >= 0) {
            ::dup2(nullFd, STDERR_FILENO);
            ::close(nullFd);
        }
        ::execve(argv[0], argv.data(), environment.data());
        ::_exit(127);
    }

    ::close(framePipe[1]);
    {
        std::lock_guard<std::mutex> lock(impl_->childMutex);
        impl_->childPid = static_cast<int>(childPid);
    }
    impl_->readFd = framePipe[0];
    impl_->state.store(DecoderState::Running);
    impl_->running.store(true);
    impl_->reader = std::thread([this]() { impl_->readLoop(); });
    return xc::core::Result<void>::ok();
}

void SoftwareVideoDecoder::stop() {
    impl_->running.store(false);
    impl_->spaceAvailable.notify_all();
    {
        std::lock_guard<std::mutex> lock(impl_->childMutex);
        if (impl_->childPid > 0) {
            ::kill(impl_->childPid, SIGKILL);
        }
    }
    if (impl_->reader.joinable()) {
        impl_->reader.join();
    }
    if (impl_->readFd >= 0) {
        ::close(impl_->readFd);
        impl_->readFd = -1;
    }
    {
        // 兜底回收：线程从未启动（fork 之后立即失败）时由这里 waitpid。
        std::lock_guard<std::mutex> lock(impl_->childMutex);
        if (impl_->childPid > 0) {
            int status = 0;
            while (::waitpid(impl_->childPid, &status, 0) < 0 && errno == EINTR) {
            }
            impl_->childPid = -1;
        }
    }
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->queue.clear();
        impl_->retired.clear();
    }
    impl_->state.store(DecoderState::Idle);
}

bool SoftwareVideoDecoder::takeFrame(double targetSec, double staleTolSec,
                                    VideoFrame* out) {
    if (out == nullptr) {
        return false;
    }
    std::lock_guard<std::mutex> lock(impl_->mutex);
    std::deque<VideoFrame> consumed;
    while (!impl_->queue.empty() && impl_->queue.front().pts <= targetSec) {
        consumed.push_back(impl_->queue.front());
        impl_->queue.pop_front();
    }
    if (consumed.empty()) {
        return false;
    }
    // 中间被越过的帧全部退役回缓冲池，只把最新的一帧交给调用方。
    for (std::size_t index = 0; index + 1 < consumed.size(); ++index) {
        impl_->retireLocked(consumed[index].pixels);
    }
    VideoFrame candidate = consumed.back();
    if (candidate.pts < targetSec - staleTolSec) {
        impl_->dropped.fetch_add(1, std::memory_order_relaxed);
    }
    impl_->spaceAvailable.notify_one();
    *out = std::move(candidate);
    return true;
}

DecoderState SoftwareVideoDecoder::state() const noexcept {
    return impl_->state.load();
}

std::string SoftwareVideoDecoder::lastError() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->error;
}

std::uint64_t SoftwareVideoDecoder::decodedFrames() const noexcept {
    return impl_->decoded.load();
}

std::uint64_t SoftwareVideoDecoder::droppedFrames() const noexcept {
    return impl_->dropped.load();
}

int SoftwareVideoDecoder::childExitCode() const noexcept {
    return impl_->childExitCode.load();
}

}  // namespace xc::video
