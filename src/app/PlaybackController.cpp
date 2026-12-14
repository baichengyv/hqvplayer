#include "xinchuang/app/PlaybackController.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <iterator>
#include <mutex>
#include <string>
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
#include "xinchuang/dav/DavFormatDetector.hpp"
#include "xinchuang/dav/DavRemuxer.hpp"
#include "xinchuang/player/MpvPlayer.hpp"
#include "xinchuang/probe/FfprobeRunner.hpp"
#include "xinchuang/repair/FfmpegRepairer.hpp"
#include "xinchuang/video/MediaStreamProbe.hpp"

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

// 大小写不敏感的 .dav 判定（监控导出可能写成 .DAV）。
bool hasDavExtension(const std::string& path) {
    std::string ext = extensionOf(path);
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return ext == ".dav";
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
    std::thread davThread;
    std::atomic<bool> positionRunning{false};
    // 当前媒体是否含音轨：软件渲染后端据此选择主时钟（音频时钟 / 墙钟）。
    std::atomic<bool> currentHasAudio{true};
    // 当前视频帧参数。软件后端下 mpv 不解析视频轨（vid=no），width/height
    // 恒为 0，因此尺寸/帧率统一由 src/video 的 ffprobe 探测结果提供。
    std::atomic<int> currentWidth{0};
    std::atomic<int> currentHeight{0};
    std::atomic<double> currentFps{0.0};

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
        if (davThread.joinable()) {
            davThread.join();
        }
    }

    // 大华 DAV 转封装缓存路径：路径 + 大小 + mtime 做 FNV-1a，源文件变动即失效。
    std::string davCachePath(const FileMeta& meta) const {
        std::uint64_t hash = 1469598103934665603ULL;
        const std::string seed = meta.path + "|" + std::to_string(meta.size) + "|" +
                                 std::to_string(meta.mtimeNs);
        for (const char raw : seed) {
            hash ^= static_cast<unsigned char>(raw);
            hash *= 1099511628211ULL;
        }
        char name[32] = {0};
        std::snprintf(name, sizeof(name), "%016llx.mkv",
                      static_cast<unsigned long long>(hash));
        std::string directory = cfg.cacheDir;
        while (!directory.empty() && directory.back() == '/') {
            directory.pop_back();
        }
        directory += "/dav";
        if (::mkdir(directory.c_str(), 0755) != 0 && errno != EEXIST) {
            std::cerr << kLogPrefix << " 创建 DAV 缓存目录失败：" << directory
                      << std::endl;
        }
        return directory + "/" + name;
    }

    // 大华专有封装（DAHUA 文件头 / DHAV 块）专用入口：
    // 随包 FFmpeg 3.4 没有 dhav 解封装器，先用内置解封装器抽出裸流，
    // 再重封装为 Matroska（音视频均 copy）交给 mpv。转换在后台线程执行，
    // 完成后自动开播；同一源文件的转换结果按指纹缓存复用。
    Result<void> openDahuaContainer(const std::string& path, const FileMeta& meta) {
        const std::string cachedMkv = davCachePath(meta);
        struct stat cachedStat{};
        if (::stat(cachedMkv.c_str(), &cachedStat) == 0 && cachedStat.st_size > 0) {
            xc::player::PlayOptions options;
            options.path = cachedMkv;
            // 代理文件是音视频 copy 的重封装，尺寸/帧率/音轨均可直接探测。
            const xc::video::MediaStreamInfo streams =
                xc::video::probeMediaStreams(cfg.ffprobePath, cachedMkv);
            options.hasAudio = streams.hasAudio;
            setVideoParams(streams.width, streams.height, streams.frameRate,
                           streams.hasAudio);
            Result<void> played = player->play(options);
            if (played.isOk()) {
                notifyStatus("大华 DAV 已转换，命中缓存直接播放");
                notifyDuration(player->durationSec());
                notifyVideoSource(cachedMkv, 0.0);
                return Result<void>::ok();
            }
        }

        notifyStatus("正在解析大华 DAV 封装（首次打开需转换，请稍候）…");
        if (davThread.joinable()) {
            davThread.join();
        }
        davThread = std::thread([this, path, cachedMkv]() {
            xc::dav::DavStreamInfo info;
            std::string error;
            const bool converted = xc::dav::remuxToMatroska(
                path, cfg.ffmpegPath, cachedMkv, &info, &error);
            {
                std::lock_guard<std::mutex> lock(playlistMutex);
                if (currentPath != path) {
                    return;  // 用户已切到别的文件，转换结果留作缓存。
                }
            }
            if (!converted) {
                std::cerr << kLogPrefix << " 大华 DAV 转换失败：" << error
                          << std::endl;
                notifyStatus("大华 DAV 转换失败：" + error);
                return;
            }
            xc::player::PlayOptions options;
            options.path = cachedMkv;
            // 大华块头扩展区已经给出尺寸/帧率/音频格式，空格式表示无音轨。
            options.hasAudio = !info.audioFormat.empty();
            setVideoParams(info.width, info.height,
                           static_cast<double>(info.frameRate),
                           options.hasAudio);
            Result<void> played = player->play(options);
            if (!played.isOk()) {
                notifyStatus("DAV 转换完成但播放失败：" + played.message);
                return;
            }
            char message[256] = {0};
            std::snprintf(message, sizeof(message),
                          "大华 DAV 已转换（%dx%d %dfps %.1f 秒%s）", info.width,
                          info.height, info.frameRate, info.durationSec,
                          info.audioFormat.empty() ? "，无音频" : "，含音频");
            notifyStatus(message);
            notifyDuration(player->durationSec());
            notifyVideoSource(cachedMkv, 0.0);
        });
        return Result<void>::ok();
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

    // 通知 UI 真正在建播放的媒体源（DAV 是 MKV 代理，缓存命中是代理文件）。
    // positionSec 为起播位置：代理切换时继承进度，避免解码从 0 重来。
    void notifyVideoSource(const std::string& path, double positionSec) {
        std::lock_guard<std::mutex> lock(callbackMutex);
        if (callbacks.onVideoSource) {
            callbacks.onVideoSource(path, positionSec);
        }
    }

    // 统一写入软件渲染所需的视频参数（尺寸/帧率/有无音轨）。
    void setVideoParams(int width, int height, double frameRate, bool hasAudio) {
        currentWidth.store(width > 0 ? width : 0);
        currentHeight.store(height > 0 ? height : 0);
        currentFps.store(frameRate > 0.0 ? frameRate : 0.0);
        currentHasAudio.store(hasAudio);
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

    // 大华专有封装优先走内置解封装 + 重封装链路，绕开 ffprobe/修复流程
    // （那套流程依赖 lavf 能识别容器，而 FFmpeg 3.4 没有 dhav 解封装器）。
    if (xc::dav::isDahuaDav(path)) {
        return impl_->openDahuaContainer(path, meta);
    }

    // 场景 B：元数据快速命中，直接播缓存代理，不探测、不修复。
    const Result<std::string> cached = impl_->cache.findByMeta(meta, now);
    if (cached.isOk()) {
        xc::player::PlayOptions options;
        options.path = cached.value;
        // 代理是原文件的重封装，尺寸/帧率/音轨均需确认（未知按有音频兜底）。
        const xc::video::MediaStreamInfo streams =
            xc::video::probeMediaStreams(impl_->cfg.ffprobePath, cached.value);
        options.hasAudio = streams.hasAudio;
        impl_->setVideoParams(streams.width, streams.height, streams.frameRate,
                              streams.hasAudio);
        Result<void> played = impl_->player->play(options);
        if (!played.isOk()) {
            return played;
        }
        impl_->notifyStatus("命中缓存代理，直接播放");
        impl_->notifyDuration(impl_->player->durationSec());
        impl_->notifyVideoSource(cached.value, 0.0);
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

    // DAV 兜底：随包 FFmpeg 3.4 没有大华专有 dhav 解封装器，但多数 .dav 实际是
    // MPEG-TS/PS 或裸 H.264/H.265 流，探测后可强制对应 lavf 格式播放。
    xc::core::MpvPreset playPreset = presetResult.value;
    std::string playbackStatus = "播放中";
    if (hasDavExtension(path)) {
        const xc::dav::DavDetectionResult detection =
            xc::dav::DavFormatDetector().detect(path, impl_->cfg.ffprobePath);
        if (detection.detected && !detection.format.empty()) {
            // 探测到真实封装：强制 demuxer-lavf-format（仅作用于下一次 loadfile）。
            playPreset.extraOptions.emplace_back("demuxer-lavf-format",
                                                 detection.format);
            playbackStatus = "DAV 探测为 " + detection.format + " 封装（" +
                             detection.codec + "），已强制对应解封装器";
        } else if (detection.detected) {
            playbackStatus = "DAV 默认解封装可解析（" + detection.codec +
                             "），按默认参数播放";
        } else {
            playbackStatus =
                "DAV 专有封装需要 FFmpeg 4.0+ 的 dhav 解封装器，当前包内 "
                "FFmpeg 3.4 可能无法解码；已按 MPEG-TS/裸流兜底尝试";
        }
    }

    // 先播后修：用尽力参数立即出首帧，不把重封装挡在首帧前。
    xc::player::PlayOptions originalOptions;
    originalOptions.path = path;
    originalOptions.preset = playPreset;
    // 探测失败时 profile.hasAudio 为猜值（false）：软件渲染后端按"无音轨"
    // 会让 mpv 保留视频解复用，方向安全（不会误判成 EOF）。
    originalOptions.hasAudio = profile.hasAudio;
    // 软件渲染需要真实的帧尺寸/帧率：探测成功后直接复用，猜值不足时补一次
    // ffprobe（约 40ms，仅发生在探测降级路径）。
    if (profile.width > 0 && profile.height > 0) {
        impl_->setVideoParams(profile.width, profile.height, profile.frameRate,
                              profile.hasAudio);
    } else {
        const xc::video::MediaStreamInfo streams = xc::video::probeMediaStreams(
            impl_->cfg.ffprobePath, path);
        impl_->setVideoParams(streams.width, streams.height, streams.frameRate,
                              profile.hasAudio || streams.hasAudio);
    }
    Result<void> played = impl_->player->play(originalOptions);
    if (!played.isOk()) {
        return played;
    }
    impl_->notifyStatus(playbackStatus);
    impl_->notifyDuration(impl_->player->durationSec());
    impl_->notifyVideoSource(path, 0.0);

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
         preset = presetResult.value, fingerprint, digest, meta,
         hasAudio = profile.hasAudio, width = profile.width,
         height = profile.height, frameRate = profile.frameRate]() {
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
            proxyOptions.hasAudio = hasAudio;
            impl_->setVideoParams(width, height, frameRate, hasAudio);
            Result<void> switched = impl_->player->play(proxyOptions);
            if (switched.isOk()) {
                impl_->player->seek(mapping.proxyPositionSec, true);
                impl_->notifyStatus("已切换到优化代理");
                impl_->notifyVideoSource(proxyPath, mapping.proxyPositionSec);
            } else {
                impl_->notifyStatus("代理切换失败，保留原文件播放");
            }
            impl_->cache.releaseSlot();
        });
    return Result<void>::ok();
}

Result<void> PlaybackController::openAudioFile(const std::string& path) {
    if (path.empty()) {
        return Result<void>::fail(ResultCode::InvalidArgument, "音频路径为空");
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
    // 纯音频无需容器索引/时间戳修复，直接用默认预设播放，跳过探测与后台代理。
    xc::player::PlayOptions options;
    options.path = path;
    options.hasAudio = true;
    // 纯音频：清掉视频参数，避免 UI 用上一个视频的尺寸起步。
    impl_->setVideoParams(0, 0, 0.0, true);
    Result<void> played = impl_->player->play(options);
    if (!played.isOk()) {
        return played;
    }
    impl_->notifyStatus("音频播放中");
    impl_->notifyDuration(impl_->player->durationSec());
    // 空字符串：当前媒体无需视频解码（UI 侧清空画面即可）。
    impl_->notifyVideoSource(std::string(), 0.0);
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
double PlaybackController::durationSec() const {
    return impl_->player->durationSec();
}
void PlaybackController::setVolume(int vol) { impl_->player->setVolume(vol); }
void PlaybackController::setSpeed(double speed) {
    impl_->player->setSpeed(speed);
}

std::string PlaybackController::ffmpegPath() const { return impl_->cfg.ffmpegPath; }

int PlaybackController::videoWidth() const { return impl_->currentWidth.load(); }

int PlaybackController::videoHeight() const { return impl_->currentHeight.load(); }

double PlaybackController::containerFps() const {
    const double cached = impl_->currentFps.load();
    if (cached > 0.0) {
        return cached;
    }
    // 兜底：mpv 侧容器帧率（软件后端下通常为 0，仅在 mpv 后端有意义）。
    return impl_->player->containerFps();
}

bool PlaybackController::currentHasAudio() const {
    return impl_->currentHasAudio.load();
}

}  // namespace xc::app
