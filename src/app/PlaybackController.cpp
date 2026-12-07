#include "xinchuang/app/PlaybackController.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <iterator>
#include <mutex>
#include <thread>
#include <utility>

#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include "xinchuang/app/AppConfig.hpp"
#include "xinchuang/core/Disposition.hpp"
#include "xinchuang/core/FileFingerprint.hpp"
#include "xinchuang/core/LruProxyCache.hpp"
#include "xinchuang/core/ProfileRules.hpp"
#include "xinchuang/core/ProgressMapper.hpp"
#include "xinchuang/core/RepairPolicy.hpp"
#include "xinchuang/player/MpvPlayer.hpp"
#include "xinchuang/probe/FfprobeRunner.hpp"
#include "xinchuang/repair/FfmpegRepairer.hpp"

namespace xc::app {
namespace {

using xc::core::Bytes;
using xc::core::Disposition;
using xc::core::FileMeta;
using xc::core::Fingerprint;
using xc::core::MediaProfile;
using xc::core::ProfileDigest;
using xc::core::RepairDecision;
using xc::core::Result;
using xc::core::ResultCode;
using xc::core::Tick;

const char* kLogPrefix = "[app]";
constexpr Bytes kRepairEstimateBytes = 256ULL * 1024ULL * 1024ULL;

std::string extensionOf(const std::string& path) {
    const std::size_t dot = path.find_last_of('.');
    const std::size_t slash = path.find_last_of('/');
    if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) {
        return path.substr(dot);
    }
    return std::string();
}

FileMeta statFile(const std::string& path) {
    FileMeta meta;
    meta.path = path;
    struct stat fileStat{};
    if (::stat(path.c_str(), &fileStat) == 0) {
        meta.size = static_cast<Bytes>(fileStat.st_size);
        meta.inode = static_cast<std::uint64_t>(fileStat.st_ino);
#if defined(__APPLE__)
        const auto& mtime = fileStat.st_mtimespec;
#else
        const auto& mtime = fileStat.st_mtim;
#endif
        meta.mtimeNs = static_cast<std::uint64_t>(mtime.tv_sec) *
                           1000000000ULL +
                       static_cast<std::uint64_t>(mtime.tv_nsec);
    }
    return meta;
}

Bytes availableDiskBytes(const std::string& directory) {
    struct statvfs vfs{};
    if (::statvfs(directory.c_str(), &vfs) != 0) {
        return 0;
    }
    return static_cast<Bytes>(vfs.f_bavail) * static_cast<Bytes>(vfs.f_frsize);
}

std::string proxyPathFor(const AppConfig& cfg, const Fingerprint& fingerprint) {
    std::string directory = cfg.cacheDir;
    while (!directory.empty() && directory.back() == '/') {
        directory.pop_back();
    }
    return directory + "/" + fingerprint.value.substr(0, 16) + ".mp4";
}

// 物理删除只在 app 层执行；core 的 LruProxyCache 仅产出计划。
void executeEviction(const xc::core::EvictionPlan& plan,
                     xc::core::LruProxyCache& cache) {
    for (const std::string& path : plan.pathsToRemove) {
        if (::remove(path.c_str()) != 0 && errno != ENOENT) {
            std::cerr << kLogPrefix << " 删除过期代理失败：" << path << std::endl;
            continue;
        }
        std::cout << kLogPrefix << " 已删除过期代理：" << path << std::endl;
    }
    cache.applyEviction(plan);
}

}  // namespace

struct PlaybackController::Impl {
    AppConfig cfg;
    std::unique_ptr<xc::probe::IFfprobeRunner> probe;
    std::unique_ptr<xc::repair::IFfmpegRepairer> repairer;
    std::unique_ptr<xc::player::IMpvPlayer> player;
    PlaybackCallbacks callbacks;
    std::vector<std::string> playlist;
    std::size_t currentIndex{0};
    std::string currentPath;
    xc::core::LruProxyCache cache;
    xc::core::ProfileRules rules;
    xc::core::RepairPolicy repairPolicy;
    xc::core::ProgressMapper progressMapper;
    std::atomic<Tick> tick{0};
    std::mutex callbackMutex;
    std::mutex playlistMutex;
    std::thread repairThread;
    std::thread positionThread;
    std::atomic<bool> positionRunning{false};

    Impl(const AppConfig& config,
         std::unique_ptr<xc::probe::IFfprobeRunner> probeRunner,
         std::unique_ptr<xc::repair::IFfmpegRepairer> ffmpegRepairer,
         std::unique_ptr<xc::player::IMpvPlayer> mpvPlayer)
        : cfg(config),
          probe(std::move(probeRunner)),
          repairer(std::move(ffmpegRepairer)),
          player(std::move(mpvPlayer)),
          cache(config.cacheQuota),
          progressMapper(config.rollbackToleranceSec) {}

    ~Impl() {
        positionRunning.store(false);
        if (positionThread.joinable()) {
            positionThread.join();
        }
        if (repairThread.joinable()) {
            repairThread.join();
        }
    }

    void notifyStatus(const std::string& text) {
        std::lock_guard<std::mutex> lock(callbackMutex);
        if (callbacks.onStatus) {
            callbacks.onStatus(text);
        }
    }

    void notifyPosition(double position) {
        std::lock_guard<std::mutex> lock(callbackMutex);
        if (callbacks.onPosition) {
            callbacks.onPosition(position);
        }
    }

    void notifyDuration(double duration) {
        std::lock_guard<std::mutex> lock(callbackMutex);
        if (callbacks.onDuration) {
            callbacks.onDuration(duration);
        }
    }

    void notifyEnded() {
        std::lock_guard<std::mutex> lock(callbackMutex);
        if (callbacks.onPlaybackEnded) {
            callbacks.onPlaybackEnded();
        }
    }

    void runPositionLoop() {
        while (positionRunning.load()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            notifyPosition(player->positionSec());
            notifyDuration(player->durationSec());
        }
    }
};

PlaybackController::PlaybackController(
    const AppConfig& cfg, std::unique_ptr<xc::probe::IFfprobeRunner> probe,
    std::unique_ptr<xc::repair::IFfmpegRepairer> repairer,
    std::unique_ptr<xc::player::IMpvPlayer> player)
    : impl_(new Impl(cfg, std::move(probe), std::move(repairer),
                     std::move(player))) {
    impl_->player->setEndCallback([this]() { impl_->notifyEnded(); });
    impl_->player->setErrorCallback([this](std::string message) {
        impl_->notifyStatus("播放错误：" + message);
    });
    impl_->positionRunning.store(true);
    impl_->positionThread = std::thread([this]() { impl_->runPositionLoop(); });
}

PlaybackController::~PlaybackController() = default;

void PlaybackController::setCallbacks(PlaybackCallbacks cb) {
    std::lock_guard<std::mutex> lock(impl_->callbackMutex);
    impl_->callbacks = std::move(cb);
}

Result<void> PlaybackController::attachVideoWindow(void* handle) {
    return impl_->player->initialize(handle);
}

Result<void> PlaybackController::openFile(const std::string& path) {
    if (path.empty()) {
        return Result<void>::fail(ResultCode::InvalidArgument, "文件路径为空");
    }

    {
        std::lock_guard<std::mutex> lock(impl_->playlistMutex);
        impl_->currentPath = path;
        const auto it = std::find(impl_->playlist.begin(), impl_->playlist.end(), path);
        impl_->currentIndex = it == impl_->playlist.end()
                                  ? 0
                                  : static_cast<std::size_t>(
                                        std::distance(impl_->playlist.begin(), it));
    }

    const FileMeta meta = statFile(path);
    const Tick now = ++impl_->tick;

    // 场景 B：元数据快速命中，直接播缓存代理，不探测、不修复。
    const Result<std::string> cached = impl_->cache.findByMeta(meta, now);
    if (cached.isOk()) {
        xc::player::PlayOptions options;
        options.path = cached.value;
        Result<void> played = impl_->player->play(options);
        if (!played.isOk()) {
            return played;
        }
        impl_->notifyStatus("命中缓存代理，直接播放");
        impl_->notifyDuration(impl_->player->durationSec());
        return Result<void>::ok();
    }

    xc::probe::ProbeRequest request;
    request.filePath = path;
    request.ffprobePath = impl_->cfg.ffprobePath;
    request.timeoutMs = impl_->cfg.probeTimeoutMs;
    const Result<MediaProfile> probed = impl_->probe->probe(request);
    MediaProfile profile = probed.isOk()
                               ? probed.value
                               : MediaProfile::guessByExtension(extensionOf(path), meta.size);
    profile.fileSizeBytes = meta.size;

    const ProfileDigest digest = xc::core::FileFingerprint::digest(profile);
    const Fingerprint fingerprint = xc::core::FileFingerprint::compute(meta, digest);
    const Disposition disposition = impl_->rules.evaluate(profile);
    const Result<xc::core::MpvPreset> presetResult =
        impl_->rules.lookupPreset(profile, disposition);
    if (!presetResult.isOk()) {
        return Result<void>::fail(presetResult.code, presetResult.message);
    }

    // 先播后修：用尽力参数立即出首帧，不把重封装挡在首帧前。
    xc::player::PlayOptions originalOptions;
    originalOptions.path = path;
    originalOptions.preset = presetResult.value;
    Result<void> played = impl_->player->play(originalOptions);
    if (!played.isOk()) {
        return played;
    }
    impl_->notifyStatus("播放中");
    impl_->notifyDuration(impl_->player->durationSec());

    const bool slotAcquired = impl_->cache.tryAcquireSlot();
    xc::core::RepairContext context;
    context.disposition = disposition;
    context.fingerprintCached = impl_->cache.find(fingerprint, now).isOk();
    context.slotAvailable = slotAcquired;
    context.availableDiskBytes = availableDiskBytes(impl_->cfg.cacheDir);
    context.cacheUsedBytes = impl_->cache.usedBytes();
    context.quotaBytes = impl_->cfg.cacheQuota;
    xc::core::RepairVerdict verdict = impl_->repairPolicy.decide(context);

    // 场景 C：磁盘不足时先尝试清理旧代理，再判一次。
    if (verdict.decision == RepairDecision::DegradeNoSpace) {
        executeEviction(impl_->cache.planEviction(kRepairEstimateBytes), impl_->cache);
        context.availableDiskBytes = availableDiskBytes(impl_->cfg.cacheDir);
        verdict = impl_->repairPolicy.decide(context);
    }

    if (verdict.decision != RepairDecision::RemuxNeeded) {
        if (slotAcquired) {
            impl_->cache.releaseSlot();
        }
        if (verdict.decision == RepairDecision::DegradeBusy ||
            verdict.decision == RepairDecision::DegradeNoSpace) {
            std::cout << kLogPrefix << " " << verdict.reason << std::endl;
            impl_->notifyStatus(verdict.reason);
        }
        return Result<void>::ok();
    }

    // 配额淘汰在真正生成代理前完成。
    executeEviction(impl_->cache.planEviction(kRepairEstimateBytes), impl_->cache);

    xc::core::ProxyEntry generating;
    generating.fingerprint = fingerprint;
    generating.sourceMeta = meta;
    generating.digest = digest;
    generating.proxyPath = proxyPathFor(impl_->cfg, fingerprint);
    generating.generating = true;
    generating.ready = false;
    impl_->cache.upsert(generating, ++impl_->tick);

    if (impl_->repairThread.joinable()) {
        impl_->repairThread.join();
    }
    impl_->repairThread = std::thread(
        [this, sourcePath = path, proxyPath = generating.proxyPath,
         preset = presetResult.value, fingerprint, digest, meta]() {
            xc::repair::RepairRequest request;
            request.sourcePath = sourcePath;
            request.proxyPath = proxyPath;
            request.ffmpegPath = impl_->cfg.ffmpegPath;
            const xc::repair::RepairResult result = impl_->repairer->repair(request);
            if (!result.success) {
                std::cerr << kLogPrefix << " 后台重封装失败：" << result.message
                          << std::endl;
                impl_->cache.releaseSlot();
                impl_->notifyStatus("后台修复失败，保留原文件播放");
                return;
            }

            xc::core::ProxyEntry ready;
            // 指纹键与画像摘要沿用生成阶段的快照，避免源 stat 抖动导致索引重复。
            ready.fingerprint = fingerprint;
            ready.sourceMeta = meta;
            ready.digest = digest;
            ready.proxyPath = proxyPath;
            ready.fileSizeBytes = statFile(proxyPath).size;
            ready.ready = true;
            ready.generating = false;
            impl_->cache.upsert(ready, ++impl_->tick);

            {
                std::lock_guard<std::mutex> lock(impl_->playlistMutex);
                if (impl_->currentPath != sourcePath) {
                    impl_->cache.releaseSlot();
                    return;
                }
            }

            const double originalPosition = impl_->player->positionSec();
            const double originalDuration = impl_->player->durationSec();
            const xc::core::ProgressMapping mapping = impl_->progressMapper.map(
                originalPosition, originalDuration, originalDuration, {});
            if (!mapping.acceptable) {
                std::cout << kLogPrefix << " 位置回退 " << mapping.rollbackSec
                          << " 秒，超过容忍阈值，保留原文件播放" << std::endl;
                impl_->notifyStatus("位置偏差过大，保留原文件播放");
                impl_->cache.releaseSlot();
                return;
            }

            xc::player::PlayOptions proxyOptions;
            proxyOptions.path = proxyPath;
            proxyOptions.preset = preset;
            Result<void> switched = impl_->player->play(proxyOptions);
            if (switched.isOk()) {
                impl_->player->seek(mapping.proxyPositionSec, true);
                impl_->notifyStatus("已切换到优化代理");
            } else {
                impl_->notifyStatus("代理切换失败，保留原文件播放");
            }
            impl_->cache.releaseSlot();
        });
    return Result<void>::ok();
}

void PlaybackController::setPlaylist(const std::vector<std::string>& paths) {
    std::lock_guard<std::mutex> lock(impl_->playlistMutex);
    impl_->playlist = paths;
    impl_->currentIndex = 0;
}

void PlaybackController::next() {
    std::string target;
    {
        std::lock_guard<std::mutex> lock(impl_->playlistMutex);
        if (impl_->playlist.empty()) {
            return;
        }
        impl_->currentIndex = (impl_->currentIndex + 1) % impl_->playlist.size();
        target = impl_->playlist[impl_->currentIndex];
    }
    openFile(target);
}

void PlaybackController::prev() {
    std::string target;
    {
        std::lock_guard<std::mutex> lock(impl_->playlistMutex);
        if (impl_->playlist.empty()) {
            return;
        }
        if (impl_->currentIndex == 0) {
            impl_->currentIndex = impl_->playlist.size() - 1;
        } else {
            --impl_->currentIndex;
        }
        target = impl_->playlist[impl_->currentIndex];
    }
    openFile(target);
}

void PlaybackController::play() { impl_->player->resume(); }
void PlaybackController::pause() { impl_->player->pause(); }
void PlaybackController::stop() { impl_->player->stop(); }
void PlaybackController::seek(double sec) { impl_->player->seek(sec, true); }
double PlaybackController::positionSec() const {
    return impl_->player->positionSec();
}
void PlaybackController::setVolume(int vol) { impl_->player->setVolume(vol); }
void PlaybackController::setSpeed(double speed) {
    impl_->player->setSpeed(speed);
}

}  // namespace xc::app
