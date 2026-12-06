#include <chrono>
#include <functional>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include "mini_test.hpp"
#include "stubs/FakeFfmpegRepairer.hpp"
#include "stubs/FakeFfprobeRunner.hpp"
#include "stubs/FakeMpvPlayer.hpp"
#include "xinchuang/app/AppConfig.hpp"
#include "xinchuang/app/PlaybackController.hpp"
#include "xinchuang/core/MediaProfile.hpp"
#include "xinchuang/core/Types.hpp"

namespace {

using namespace xc::core;

// 线程安全的回调记录器：后台修复线程与主线程都会触发状态回调。
struct StatusRecorder {
    std::mutex mutex;
    std::vector<std::string> statuses;

    void onStatus(const std::string& text) {
        std::lock_guard<std::mutex> lock(mutex);
        statuses.push_back(text);
    }
    bool has(const std::string& text) {
        std::lock_guard<std::mutex> lock(mutex);
        for (const auto& item : statuses) {
            if (item == text) {
                return true;
            }
        }
        return false;
    }
    std::vector<std::string> snapshot() {
        std::lock_guard<std::mutex> lock(mutex);
        return statuses;
    }
};

// 本机临时环境：真实文件供 stat() 取稳定的 size/mtime/inode，
// 真实目录供 statvfs() 判定磁盘空间；缓存目录仅用于索引，不产生真实代理。
struct TempEnv {
    std::string dir;
    std::string source;

    TempEnv() {
        const std::string suffix = std::to_string(::getpid());
        dir = "/tmp/xc_qa_pc_" + suffix;
        ::mkdir(dir.c_str(), 0700);
        source = dir + "/source.mp4";
        std::ofstream out(source, std::ios::binary);
        out << "fake-video-content-for-qa";
    }
    ~TempEnv() {
        ::remove(source.c_str());
        ::rmdir(dir.c_str());
    }
};

MediaProfile needRemuxProfile() {
    MediaProfile profile;
    profile.container = Container::Mp4;
    profile.videoCodec = VideoCodec::H264;
    profile.audioCodec = AudioCodec::Aac;
    profile.width = 1920;
    profile.height = 1080;
    profile.frameRate = 25.0;
    profile.hasFrameRateMeta = true;
    profile.hasIndex = false;  // 索引损坏 → NeedRemux
    profile.seekable = false;
    profile.hasAudio = true;
    profile.durationKnown = true;
    profile.durationSec = 100.0;
    return profile;
}

bool waitUntil(const std::function<bool()>& predicate, int timeoutMs = 5000) {
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline) {
        if (predicate()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return predicate();
}

int countCallsWithPrefix(const xc::player::FakeMpvPlayer& player,
                         const std::string& prefix) {
    int count = 0;
    for (const auto& call : player.calls) {
        if (call.rfind(prefix, 0) == 0) {
            ++count;
        }
    }
    return count;
}

xc::app::PlaybackCallbacks makeCallbacks(StatusRecorder& recorder) {
    xc::app::PlaybackCallbacks callbacks;
    callbacks.onStatus = [&recorder](const std::string& text) {
        recorder.onStatus(text);
    };
    callbacks.onPosition = [](double) {};
    callbacks.onDuration = [](double) {};
    callbacks.onPlaybackEnded = []() {};
    return callbacks;
}

}  // namespace

// QA 补充测试：与现有纯逻辑测试不重复，走真实编排层 + 三个 Fake 桩。
// 关注点：修复失败降级原文件播放、缓存命中不再探测/修复、
//        onStatus 回调顺序、attachVideoWindow(void*) 不泄漏外部类型。
int main() {
    // ===== 场景 A：修复失败 → 降级原文件播放，不切换、不 seek、无模态交互 =====
    {
        TempEnv env;
        StatusRecorder recorder;
        auto probe = std::make_unique<xc::probe::FakeFfprobeRunner>(
            Result<MediaProfile>::ok(needRemuxProfile()));
        auto repairer = std::make_unique<xc::repair::FakeFfmpegRepairer>(
            false, "模拟重封装失败");
        auto player = std::make_unique<xc::player::FakeMpvPlayer>();
        xc::player::FakeMpvPlayer* playerRaw = player.get();
        xc::repair::FakeFfmpegRepairer* repairerRaw = repairer.get();

        xc::app::AppConfig config;
        config.cacheDir = env.dir;
        {
            xc::app::PlaybackController controller(
                config, std::move(probe), std::move(repairer), std::move(player));
            controller.setCallbacks(makeCallbacks(recorder));

            // 新增入口以 void* 传递窗口句柄，头文件不引入 Qt/MPV 类型。
            EXPECT_TRUE(controller.attachVideoWindow(nullptr).isOk());
            EXPECT_EQ(playerRaw->calls[0], std::string("initialize"));

            EXPECT_TRUE(controller.openFile(env.source).isOk());
            const bool degraded = waitUntil([&recorder]() {
                return recorder.has("后台修复失败，保留原文件播放");
            });
            EXPECT_TRUE(degraded);

            // 只播放原文件一次；失败时不得播放代理、不得 seek。
            EXPECT_EQ(countCallsWithPrefix(*playerRaw, "play:"), 1);
            EXPECT_EQ(countCallsWithPrefix(*playerRaw, "seek:"), 0);
            bool playedOriginal = false;
            for (const auto& call : playerRaw->calls) {
                if (call == "play:" + env.source) {
                    playedOriginal = true;
                }
            }
            EXPECT_TRUE(playedOriginal);
            EXPECT_EQ(repairerRaw->requests.size(), static_cast<std::size_t>(1));

            const std::vector<std::string> statuses = recorder.snapshot();
            EXPECT_EQ(statuses[0], std::string("播放中"));
            EXPECT_EQ(statuses.back(), std::string("后台修复失败，保留原文件播放"));
        }
    }

    // ===== 场景 B：缓存命中 → 不重复探测、不重复修复，直接播代理 =====
    {
        TempEnv env;
        StatusRecorder recorder;
        auto probe = std::make_unique<xc::probe::FakeFfprobeRunner>(
            Result<MediaProfile>::ok(needRemuxProfile()));
        auto repairer = std::make_unique<xc::repair::FakeFfmpegRepairer>(
            true, "模拟重封装成功");
        auto player = std::make_unique<xc::player::FakeMpvPlayer>();
        xc::player::FakeMpvPlayer* playerRaw = player.get();
        xc::probe::FakeFfprobeRunner* probeRaw = probe.get();
        xc::repair::FakeFfmpegRepairer* repairerRaw = repairer.get();

        xc::app::AppConfig config;
        config.cacheDir = env.dir;
        {
            xc::app::PlaybackController controller(
                config, std::move(probe), std::move(repairer), std::move(player));
            controller.setCallbacks(makeCallbacks(recorder));

            // 首次打开：先播原文件，后台修复后切换到代理。
            EXPECT_TRUE(controller.openFile(env.source).isOk());
            const bool switched = waitUntil([&recorder]() {
                return recorder.has("已切换到优化代理");
            });
            EXPECT_TRUE(switched);
            EXPECT_EQ(probeRaw->requests.size(), static_cast<std::size_t>(1));
            EXPECT_EQ(repairerRaw->requests.size(), static_cast<std::size_t>(1));
            EXPECT_EQ(countCallsWithPrefix(*playerRaw, "play:"), 2);
            EXPECT_EQ(countCallsWithPrefix(*playerRaw, "seek:"), 1);

            const std::vector<std::string> before = recorder.snapshot();
            EXPECT_EQ(before[0], std::string("播放中"));
            EXPECT_EQ(before.back(), std::string("已切换到优化代理"));

            // 再次打开同一文件：应命中缓存，不探测、不修复。
            EXPECT_TRUE(controller.openFile(env.source).isOk());
            const bool cacheHit = waitUntil([&recorder]() {
                return recorder.has("命中缓存代理，直接播放");
            });
            EXPECT_TRUE(cacheHit);
            EXPECT_EQ(probeRaw->requests.size(), static_cast<std::size_t>(1));
            EXPECT_EQ(repairerRaw->requests.size(), static_cast<std::size_t>(1));
            EXPECT_EQ(countCallsWithPrefix(*playerRaw, "play:"), 3);

            const std::vector<std::string> after = recorder.snapshot();
            EXPECT_EQ(after.size(), before.size() + 1);
            EXPECT_EQ(after[0], std::string("播放中"));
            EXPECT_EQ(after[1], std::string("已切换到优化代理"));
            EXPECT_EQ(after[2], std::string("命中缓存代理，直接播放"));
        }
    }

    return MINI_TEST_REPORT("test_qa_playback_controller");
}
