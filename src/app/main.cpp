// 应用入口：唯一 QApplication 实例；外部依赖实现在此组装后注入控制器。
#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>

#include <clocale>
#include <cstdlib>
#include <memory>

#include "xinchuang/app/AppConfig.hpp"
#include "xinchuang/app/MimeRegistrar.hpp"
#include "xinchuang/app/PlaybackController.hpp"
#include "xinchuang/brand/LogoArt.hpp"
#include "xinchuang/player/MpvPlayer.hpp"
#include "xinchuang/probe/FfprobeRunner.hpp"
#include "xinchuang/repair/FfmpegRepairer.hpp"
#include "xinchuang/ui/MainWindow.hpp"
#include "xinchuang/ui/Theme.hpp"

namespace {

// 把桌面环境传入的参数还原成本地路径。
// 银河麒麟 / 文件管理器可能传 file:// URI（含百分号编码），也可能直接传路径。
QString normalizeStartupArgument(const QString& raw) {
    QString candidate = raw;
    const bool looksLikeFileUri =
        candidate.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive);
    if (looksLikeFileUri) {
        const QUrl url = QUrl::fromEncoded(raw.toUtf8(), QUrl::TolerantMode);
        if (url.isValid() && url.isLocalFile()) {
            const QString localPath = url.toLocalFile();
            if (!localPath.isEmpty()) {
                candidate = localPath;
            }
        } else {
            // 非标准 file: URI 的兜底：剥前缀后做百分号解码。
            QString stripped = candidate.mid(QStringLiteral("file:").size());
            while (stripped.startsWith(QStringLiteral("//"))) {
                stripped.remove(0, 2);
            }
            candidate = QUrl::fromPercentEncoding(stripped.toUtf8());
        }
    } else if (candidate.contains(QLatin1Char('%'))) {
        // 纯路径但含百分号编码时，仅在解码后确实存在时采用解码结果。
        const QString decoded =
            QUrl::fromPercentEncoding(candidate.toUtf8());
        if (decoded != candidate && QFileInfo::exists(decoded)) {
            candidate = decoded;
        }
    }
    return candidate;
}

// 从命令行参数（索引 0 为程序路径）中取第一个真实存在的文件。
// 跳过以 '-' 开头的开关参数，供桌面入口 `Exec=hqvplayer %f` 双击打开时使用。
QString firstStartupMediaFile(const QStringList& arguments) {
    for (int index = 1; index < arguments.size(); ++index) {
        const QString raw = arguments.at(index);
        if (raw.isEmpty() || raw.startsWith(QLatin1Char('-'))) {
            continue;
        }
        const QString candidate = normalizeStartupArgument(raw);
        if (candidate.isEmpty()) {
            continue;
        }
        const QFileInfo info(candidate);
        if (info.exists() && info.isFile()) {
            return info.absoluteFilePath();
        }
    }
    return QString();
}

}  // namespace

int main(int argc, char* argv[]) {
    // mpv 要求数值 locale 为 C，否则内部解析警告；仅影响数字格式，不改界面语言。
    std::setlocale(LC_NUMERIC, "C");

    QApplication application(argc, argv);

    // 银河麒麟适配：设置应用名使 QStandardPaths 落到应用名专属目录。
    QCoreApplication::setApplicationName(QStringLiteral("hqvplayer"));
    // QSettings 归属（侧栏宽度、默认播放器问答标记等）。
    QCoreApplication::setOrganizationName(QStringLiteral("hqvplayer"));
    QCoreApplication::setApplicationVersion(QStringLiteral(XC_APP_VERSION));

    // 0.6.0：主题先装（qss 令牌替换 + 字体族探测），保证后续所有控件拿到同一套样式。
    xc::ui::Theme::install(&application);
    // 窗口/任务栏图标：0.6.2 起用用户提供的 Q 标（抠图透明底），随 qrc 内嵌；
    // 读不到资源时退回 LogoArt 程序化绘制（交付 Qt 无 QtSvg，SVG 资源无法渲染）。
    QIcon appIcon(QStringLiteral(":/brand/hqvplayer-logo.png"));
    if (appIcon.isNull()) {
        appIcon = QIcon(xc::brand::renderLogo(64, true));
    }
    application.setWindowIcon(appIcon);

    // 0.5.1 缺陷修复：银河麒麟上 .dav 未被识别为视频（系统未定义 video/x-dav，
    // 且 kare 安装的桌面入口不在宿主默认搜索路径）。这里在用户级补齐 MIME 定义、
    // 桌面入口与默认关联；幂等、静默，失败只留一行 stderr，不影响播放器启动。
    (void)xc::app::ensureDavMimeRegistered();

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

    // 双击文件启动（桌面入口 Exec=hqvplayer %f）时，把命令行里的文件路径交给主窗口。
    // 必须在 show() 之后投递到事件循环：mpv 已绑定 surface 的原生窗口句柄，
    // 且窗口完成映射后再加载文件，首帧渲染与位置轮询都最稳。
    const QString startupMedia =
        firstStartupMediaFile(QCoreApplication::arguments());

    xc::ui::MainWindow window(std::move(controller));
    window.show();
    if (!startupMedia.isEmpty()) {
        QTimer::singleShot(0, &window, [&window, startupMedia]() {
            window.openFile(startupMedia.toStdString());
        });
    }
    return application.exec();
}
