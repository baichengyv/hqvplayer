// 拖放自测探针（0.5.2 缺陷修复的取证程序，不打包、不安装）。
//
// 目的：在没有 xdotool / 人工鼠标的环境里，把 Qt 的拖放事件"真实地"投递给
// 真正的 MainWindow（含真实 PlaybackController + 真实 MpvPlayer + 真实 ffmpeg
// 解码子进程），然后断言：
//   * 事件是否被主窗口接受（accepted）；
//   * 播放列表条目数是否按预期增加；
//   * 软件渲染后端是否真的拿到帧（说明播放器内核已打开文件并在出画）；
//   * 视频区是否显示了拖入提示层（hover 模式）；
//   * 状态栏文案（接受 / 拒绝原因）。
//
// 用法（必须先配置好 Qt 平台插件与 mpv/ffmpeg 环境，见运行脚本）：
//   hqvplayer-dnd-probe --file /path/a.mp4 [--file /path/b.dav ...]
//                       [--url http://example.com/x.mp4]
//                       [--hover] [--wait 8] [--shot /tmp/out.png]
//                       [--expect-items 2] [--expect-frame 1]
//
// 退出码：0 = 全部期望满足；1 = 期望未满足；2 = 参数/初始化问题。
#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QLabel>
#include <QListWidget>
#include <QMimeData>
#include <QPixmap>
#include <QPoint>
#include <QStatusBar>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QWidget>

#include <clocale>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "xinchuang/app/AppConfig.hpp"
#include "xinchuang/app/PlaybackController.hpp"
#include "xinchuang/player/MpvPlayer.hpp"
#include "xinchuang/probe/FfprobeRunner.hpp"
#include "xinchuang/repair/FfmpegRepairer.hpp"
#include "xinchuang/ui/MainWindow.hpp"
#include "xinchuang/ui/VideoSurface.hpp"

namespace {

// 事件投递前的稳定等待：让主窗口完成首帧布局与 mpv 初始化。
constexpr int kStartDelayMs = 900;
// 默认观察时长（毫秒）：够 mpv 打开文件 + ffmpeg 解出首帧。
constexpr int kDefaultWaitMs = 8000;

struct Options {
    QStringList localPaths;
    QStringList remoteUrls;
    bool hoverOnly{false};
    int waitMs{kDefaultWaitMs};
    QString shotPath;
    int expectItems{-1};
    int expectFrame{-1};
    int expectHint{-1};
    bool expectAccepted{true};
};

void printUsage() {
    std::cout << "用法: hqvplayer-dnd-probe --file <path> [--file <path> ...] "
                 "[--url <url> ...] [--hover] [--wait <秒>] [--shot <png>] "
                 "[--expect-items N] [--expect-frame 0|1] [--expect-hint 0|1] "
                 "[--expect-rejected]"
              << std::endl;
}

bool parseOptions(int argc, char** argv, Options* options) {
    for (int index = 1; index < argc; ++index) {
        const std::string arg = argv[index];
        const auto next = [&](QString* out) -> bool {
            if (index + 1 >= argc) {
                return false;
            }
            *out = QString::fromLocal8Bit(argv[++index]);
            return true;
        };
        QString value;
        if (arg == "--file") {
            if (!next(&value)) {
                return false;
            }
            options->localPaths.append(value);
        } else if (arg == "--url") {
            if (!next(&value)) {
                return false;
            }
            options->remoteUrls.append(value);
        } else if (arg == "--hover") {
            options->hoverOnly = true;
        } else if (arg == "--wait") {
            if (!next(&value)) {
                return false;
            }
            options->waitMs = value.toInt() * 1000;
            if (options->waitMs <= 0) {
                options->waitMs = kDefaultWaitMs;
            }
        } else if (arg == "--shot") {
            if (!next(&value)) {
                return false;
            }
            options->shotPath = value;
        } else if (arg == "--expect-items") {
            if (!next(&value)) {
                return false;
            }
            options->expectItems = value.toInt();
        } else if (arg == "--expect-frame") {
            if (!next(&value)) {
                return false;
            }
            options->expectFrame = value.toInt();
        } else if (arg == "--expect-hint") {
            if (!next(&value)) {
                return false;
            }
            options->expectHint = value.toInt();
        } else if (arg == "--expect-rejected") {
            options->expectAccepted = false;
        } else if (arg == "--help" || arg == "-h") {
            printUsage();
            return false;
        } else {
            std::cerr << "[probe] 未知参数：" << arg << std::endl;
            return false;
        }
    }
    if (options->localPaths.isEmpty() && options->remoteUrls.isEmpty()) {
        std::cerr << "[probe] 至少需要一个 --file 或 --url" << std::endl;
        return false;
    }
    return true;
}

// 从环境变量取 ffprobe/ffmpeg 路径（与 src/app/main.cpp 的装配方式一致）。
void fillToolPathsFromEnv(xc::app::AppConfig* config) {
    const char* ffprobe = std::getenv("XC_FFPROBE");
    if (ffprobe != nullptr && ffprobe[0] != '\0') {
        config->ffprobePath = ffprobe;
    }
    const char* ffmpeg = std::getenv("XC_FFMPEG");
    if (ffmpeg != nullptr && ffmpeg[0] != '\0') {
        config->ffmpegPath = ffmpeg;
    }
    const char* cache = std::getenv("XC_CACHE_DIR");
    if (cache != nullptr && cache[0] != '\0') {
        config->cacheDir = cache;
    } else {
        config->cacheDir = std::string("/tmp/hqvplayer-dnd-probe-cache");
    }
}

QString statusText(QMainWindow* window) {
    if (window == nullptr) {
        return QString();
    }
    QStatusBar* bar = window->statusBar();
    if (bar == nullptr) {
        return QString();
    }
    QLabel* label = bar->findChild<QLabel*>(QString(), Qt::FindDirectChildrenOnly);
    if (label == nullptr) {
        const QList<QLabel*> labels = bar->findChildren<QLabel*>();
        if (!labels.isEmpty()) {
            label = labels.first();
        }
    }
    return label == nullptr ? QString() : label->text();
}

}  // namespace

int main(int argc, char* argv[]) {
    // mpv 要求数值 locale 为 C（与真实入口一致）。
    std::setlocale(LC_NUMERIC, "C");
    std::cout << "[probe] stage=start" << std::endl;
    QApplication application(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("hqvplayer-dnd-probe"));
    std::cout << "[probe] stage=qapp-ready" << std::endl;

    Options options;
    if (!parseOptions(argc, argv, &options)) {
        printUsage();
        return 2;
    }

    xc::app::AppConfig config;
    fillToolPathsFromEnv(&config);
    QDir().mkpath(QString::fromStdString(config.cacheDir));
    std::cout << "[probe] stage=config-ready ffmpeg=" << config.ffmpegPath
              << " ffprobe=" << config.ffprobePath
              << " cache=" << config.cacheDir << std::endl;

    auto controller = std::make_unique<xc::app::PlaybackController>(
        config, std::make_unique<xc::probe::FfprobeRunner>(),
        std::make_unique<xc::repair::FfmpegRepairer>(),
        std::make_unique<xc::player::MpvPlayer>());
    std::cout << "[probe] stage=controller-ready" << std::endl;

    xc::ui::MainWindow window(std::move(controller));
    std::cout << "[probe] stage=window-ready" << std::endl;
    window.resize(1180, 680);
    window.setWindowTitle(QStringLiteral("HQvPlayer 拖放自测探针"));
    window.show();
    std::cout << "[probe] stage=window-shown" << std::endl;

    QWidget* videoWidget =
        window.findChild<QWidget*>(QStringLiteral("videoSurface"));
    auto* surface = dynamic_cast<xc::ui::VideoSurface*>(videoWidget);
    auto* playlist =
        dynamic_cast<QListWidget*>(window.findChild<QWidget*>(
            QStringLiteral("playlistWidget")));
    if (surface == nullptr || playlist == nullptr) {
        std::cerr << "[probe] 未找到视频区/播放列表控件，无法断言" << std::endl;
        return 2;
    }
    std::cout << "[probe] 控件定位成功：videoSurface=" << surface
              << " playlistWidget=" << playlist << std::endl;

    // QMimeData 由探针持有，事件对象不接管所有权。
    auto* mime = new QMimeData();
    QList<QUrl> urls;
    for (const QString& path : options.localPaths) {
        urls.append(QUrl::fromLocalFile(path));
    }
    for (const QString& remote : options.remoteUrls) {
        urls.append(QUrl(remote));
    }
    mime->setUrls(urls);

    int exitCode = 0;
    bool dropAccepted = false;

    // 投递位置：视频区中央（窗口坐标系），模拟"把视频拖到画面中间"。
    const QPoint dropPos = surface->mapTo(&window, surface->rect().center());

    QTimer::singleShot(kStartDelayMs, &window, [&]() {
        QDragEnterEvent enterEvent(dropPos, Qt::CopyAction, mime, Qt::LeftButton,
                                   Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &enterEvent);
        std::cout << "[probe] DragEnter accepted="
                  << (enterEvent.isAccepted() ? 1 : 0)
                  << " dropAction=" << static_cast<int>(enterEvent.dropAction())
                  << std::endl;

        QDragMoveEvent moveEvent(dropPos, Qt::CopyAction, mime, Qt::LeftButton,
                                 Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &moveEvent);
        std::cout << "[probe] DragMove accepted="
                  << (moveEvent.isAccepted() ? 1 : 0)
                  << " dropHint=" << (surface->hasDropHint() ? 1 : 0) << std::endl;

        if (options.hoverOnly) {
            // 只验证"拖动经过"的反馈态，不放下。
            std::cout << "[probe] 模式=hover（不放下事件）" << std::endl;
        } else {
            QDropEvent dropEvent(QPointF(dropPos), Qt::CopyAction, mime,
                                 Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&window, &dropEvent);
            dropAccepted = dropEvent.isAccepted();
            std::cout << "[probe] Drop accepted=" << (dropAccepted ? 1 : 0)
                      << " dropHintAfter=" << (surface->hasDropHint() ? 1 : 0)
                      << std::endl;
            // 放下瞬间的状态栏文案（可能随后被播放进度消息覆盖，先记下来）。
            std::cout << "[probe] dropStatusText="
                      << statusText(&window).toStdString() << std::endl;
        }
    });

    QTimer::singleShot(kStartDelayMs + options.waitMs, &window, [&]() {
        const QString status = statusText(&window);
        std::cout << "[probe] playlistCount=" << playlist->count() << std::endl;
        std::cout << "[probe] dropAccepted=" << (dropAccepted ? 1 : 0)
                  << std::endl;
        std::cout << "[probe] hasFrame=" << (surface->hasFrame() ? 1 : 0)
                  << std::endl;
        std::cout << "[probe] hasActiveMedia="
                  << (surface->hasActiveMedia() ? 1 : 0) << std::endl;
        std::cout << "[probe] activeMediaPath=" << surface->activeMediaPath()
                  << std::endl;
        std::cout << "[probe] decoderError=" << surface->decoderError()
                  << std::endl;
        std::cout << "[probe] dropHint=" << (surface->hasDropHint() ? 1 : 0)
                  << std::endl;
        std::cout << "[probe] statusText=" << status.toStdString() << std::endl;

        if (!options.shotPath.isEmpty()) {
            const QPixmap shot = window.grab();
            if (shot.save(options.shotPath)) {
                std::cout << "[probe] screenshot="
                          << options.shotPath.toStdString() << std::endl;
            } else {
                std::cerr << "[probe] 截图保存失败："
                          << options.shotPath.toStdString() << std::endl;
            }
        }

        // 断言：任何一项不满足都以退出码 1 反馈，便于脚本判定。
        if (options.expectItems >= 0 && playlist->count() != options.expectItems) {
            std::cerr << "[probe] FAIL playlistCount=" << playlist->count()
                      << " 期望 " << options.expectItems << std::endl;
            exitCode = 1;
        }
        if (options.expectFrame >= 0 &&
            (surface->hasFrame() ? 1 : 0) != options.expectFrame) {
            std::cerr << "[probe] FAIL hasFrame=" << (surface->hasFrame() ? 1 : 0)
                      << " 期望 " << options.expectFrame << std::endl;
            exitCode = 1;
        }
        if (options.expectHint >= 0 &&
            (surface->hasDropHint() ? 1 : 0) != options.expectHint) {
            std::cerr << "[probe] FAIL dropHint=" << (surface->hasDropHint() ? 1 : 0)
                      << " 期望 " << options.expectHint << std::endl;
            exitCode = 1;
        }
        if (!options.hoverOnly &&
            dropAccepted != options.expectAccepted) {
            std::cerr << "[probe] FAIL dropAccepted=" << (dropAccepted ? 1 : 0)
                      << " 期望 " << (options.expectAccepted ? 1 : 0) << std::endl;
            exitCode = 1;
        }
        if (options.hoverOnly) {
            // hover 模式收尾：投递 dragLeave，确认提示层能被清除。
            QDragLeaveEvent leaveEvent;
            QCoreApplication::sendEvent(&window, &leaveEvent);
            std::cout << "[probe] afterDragLeave dropHint="
                      << (surface->hasDropHint() ? 1 : 0) << std::endl;
            if (surface->hasDropHint()) {
                std::cerr << "[probe] FAIL dragLeave 未清除提示层" << std::endl;
                exitCode = 1;
            }
        }

        delete mime;
        std::cout << "[probe] exit=" << exitCode << std::endl;
        QCoreApplication::exit(exitCode);
    });

    return application.exec();
}
