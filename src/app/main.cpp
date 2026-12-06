// 应用入口：唯一 QApplication 实例；外部依赖实现在此组装后注入控制器。
#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>
#include <QString>

#include <clocale>
#include <cstdlib>
#include <memory>

#include "xinchuang/app/AppConfig.hpp"
#include "xinchuang/app/PlaybackController.hpp"
#include "xinchuang/player/MpvPlayer.hpp"
#include "xinchuang/probe/FfprobeRunner.hpp"
#include "xinchuang/repair/FfmpegRepairer.hpp"
#include "xinchuang/ui/MainWindow.hpp"

int main(int argc, char* argv[]) {
    // mpv 要求数值 locale 为 C，否则内部解析警告；仅影响数字格式，不改界面语言。
    std::setlocale(LC_NUMERIC, "C");

    QApplication application(argc, argv);

    // 银河麒麟适配：设置应用名使 QStandardPaths 落到应用名专属目录。
    QCoreApplication::setApplicationName(QStringLiteral("hqvplayer"));

    xc::app::AppConfig config;

    // 入口装配层：仅将运行时环境变量赋给既有字段；未设置则保留基线默认值。
    const char* ffprobe_path = std::getenv("XC_FFPROBE");
    if (ffprobe_path != nullptr && ffprobe_path[0] != '\0') {
        config.ffprobePath = ffprobe_path;
    }
    const char* ffmpeg_path = std::getenv("XC_FFMPEG");
    if (ffmpeg_path != nullptr && ffmpeg_path[0] != '\0') {
        config.ffmpegPath = ffmpeg_path;
    }

    // 缓存目录：XC_CACHE_DIR 优先，否则遵循
    // ${XDG_CACHE_HOME:-$HOME/.cache}/hqvplayer/proxy。
    const char* cache_dir = std::getenv("XC_CACHE_DIR");
    if (cache_dir != nullptr && cache_dir[0] != '\0') {
        config.cacheDir = cache_dir;
    } else {
        const char* xdg_cache = std::getenv("XDG_CACHE_HOME");
        QString cache_base;
        if (xdg_cache != nullptr && xdg_cache[0] != '\0') {
            cache_base = QString::fromLocal8Bit(xdg_cache);
        } else {
            cache_base = QDir::homePath() + QStringLiteral("/.cache");
        }
        if (cache_base.isEmpty()) {
            cache_base = QStringLiteral("/tmp");
        }
        config.cacheDir =
            (cache_base + QStringLiteral("/hqvplayer/proxy")).toStdString();
    }
    QDir().mkpath(QString::fromStdString(config.cacheDir));

    auto controller = std::make_unique<xc::app::PlaybackController>(
        config, std::make_unique<xc::probe::FfprobeRunner>(),
        std::make_unique<xc::repair::FfmpegRepairer>(),
        std::make_unique<xc::player::MpvPlayer>());

    xc::ui::MainWindow window(std::move(controller));
    window.show();
    return application.exec();
}
