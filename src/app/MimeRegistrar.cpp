#include "xinchuang/app/MimeRegistrar.hpp"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <QString>
#include <QStringList>

// CMake 通过 target_compile_definitions 注入；单独编译该文件时退化为 "0.0.0"。
#ifndef XC_APP_VERSION
#define XC_APP_VERSION "0.0.0"
#endif

namespace xc::app {
namespace {

constexpr char kLogPrefix[] = "[app]";

// 外部命令最长等待时间：超过即 SIGKILL —— 注册失败宁可放弃，也不能卡住播放器启动。
constexpr int kExternalCommandTimeoutMs = 5000;
constexpr int kExternalCommandPollMs = 10;
// runExternalCommand 的返回码：路径里找不到命令（静默跳过，不 fork）。
constexpr int kCommandUnavailable = -1;

// .dav 的 MIME 定义。
// glob 让文件管理器按扩展名识别（银河麒麟 peony 走 glob），
// magic 让被改过后缀/无后缀的大华录像也能识别（DAHUA 文件头 / DHAV 块）。
constexpr char kMimePackageXml[] = R"MIMEXML(<?xml version="1.0" encoding="UTF-8"?>
<mime-info xmlns="http://www.freedesktop.org/standards/shared-mime-info">
  <mime-type type="video/x-dav">
    <comment>Dahua surveillance video</comment>
    <comment xml:lang="zh_CN">大华监控录像</comment>
    <glob pattern="*.dav"/>
    <magic priority="60">
      <match value="DAHUA" type="string" offset="0"/>
    </magic>
    <magic priority="50">
      <match value="DHAV" type="string" offset="0"/>
    </magic>
  </mime-type>
</mime-info>
)MIMEXML";

// 读不到容器内 /usr/share/applications/hqvplayer.desktop 时的兜底模板。
// 与打包脚本生成的桌面入口一致；Exec/Icon/MimeType 三行会再经 buildDesktopContent 校正。
// 0.7.0：介绍以 HQvPlayer 播放器为主语，且不再写版本号 —— 版本会变，
// 写进桌面项 tooltip 的版本字样很快就会过期（此前残留过「0.6.1 UI 改版」）。
constexpr char kBuiltinDesktopTemplate[] = R"DESKTOP([Desktop Entry]
Type=Application
Version=1.0
Name=HQvPlayer
Comment=HQvPlayer 播放器 —— 本地视频 / 音乐播放（深色自绘界面）
Comment[en_US]=HQvPlayer — local video and music player (dark frameless UI)
Exec=hqvplayer %f
Icon=hqvplayer
Terminal=false
Categories=AudioVideo;Player;Video;
MimeType=video/mp4;video/x-matroska;video/x-msvideo;video/quicktime;video/mpeg;video/x-flv;video/webm;video/x-ms-wmv;audio/mpeg;audio/mp4;audio/flac;audio/x-flac;audio/x-wav;audio/wav;audio/aac;audio/ogg;audio/x-vorbis+ogg;audio/x-ms-wma;audio/x-ape;audio/midi;video/x-dav;video/dav;
)DESKTOP";

// kare 兼容容器部署形态（deb 被 kare 装进容器后，宿主侧可见的安装根）。
// 三处联动：安装根用于判定是否处于 kare 部署，Exec 必须是宿主可执行的 kare 入口，
// Icon 必须给绝对路径（宿主找不到容器内图标主题）。
constexpr char kKareInstallRoot[] = "/opt/kare/opt/hqvplayer";
constexpr char kKareExec[] = "/usr/bin/kare run hqvplayer hqvplayer %f";
// 0.6.0：优先给 PNG(128)。宿主桌面环境自己能渲染 SVG，但 kare 内外路径不一致、
// 且部分文件管理器不做 SVG 缩放，PNG 命中率最高；SVG 保留为兜底。
constexpr char kKareIconPngPath[] =
    "/opt/kare/usr/share/icons/hicolor/128x128/apps/hqvplayer.png";
constexpr char kSystemIconPngPath[] =
    "/usr/share/icons/hicolor/128x128/apps/hqvplayer.png";
constexpr char kKareIconPath[] =
    "/opt/kare/usr/share/icons/hicolor/scalable/apps/hqvplayer.svg";
constexpr char kSystemIconPath[] =
    "/usr/share/icons/hicolor/scalable/apps/hqvplayer.svg";
constexpr char kDefaultDesktopExec[] = "hqvplayer %f";
constexpr char kDesktopFileName[] = "hqvplayer.desktop";
constexpr char kDefaultApplicationsSection[] = "[Default Applications]";

// ===== 路径与文件读写 =====

// QStandardPaths 在容器内返回宿主 $HOME 下的路径（kare 已实测双向可见）；
// 返回空时退回 XDG 约定的默认值，避免任何硬编码 ~/.local/share。
QString genericDataHome() {
    QString base =
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (base.isEmpty()) {
        base = QDir::homePath() + QStringLiteral("/.local/share");
    }
    return base;
}

QString genericConfigHome() {
    QString base =
        QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (base.isEmpty()) {
        base = QDir::homePath() + QStringLiteral("/.config");
    }
    return base;
}

bool readTextFile(const QString& path, QString& contentOut) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }
    const QByteArray raw = file.readAll();
    contentOut = QString::fromUtf8(raw);
    return true;
}

// 原子写入：先写临时文件再 rename，避免用户级配置出现半截内容。
bool writeTextFile(const QString& path, const QString& content) {
    const QFileInfo info(path);
    if (!info.absolutePath().isEmpty() && !QDir().mkpath(info.absolutePath())) {
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const QByteArray bytes = content.toUtf8();
    if (file.write(bytes) != bytes.size()) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

// ===== PATH 解析与外部命令（fork/execv，与 src/dav、src/video 的既有范式一致） =====

bool isExecutableFile(const std::string& candidate) {
    struct stat info {};
    if (::stat(candidate.c_str(), &info) != 0) {
        return false;
    }
    return S_ISREG(info.st_mode) && ::access(candidate.c_str(), X_OK) == 0;
}

// PATH 里找不到命令时返回空串 —— 调用方静默跳过，绝不抛异常、绝不报错弹窗。
std::string resolveExecutable(const std::string& program) {
    if (program.empty()) {
        return std::string();
    }
    if (program.find('/') != std::string::npos) {
        return isExecutableFile(program) ? program : std::string();
    }
    const char* pathEntries = std::getenv("PATH");
    const std::string path = (pathEntries != nullptr && pathEntries[0] != '\0')
                                 ? std::string(pathEntries)
                                 : std::string("/usr/local/bin:/usr/bin:/bin");
    std::size_t begin = 0;
    while (begin <= path.size()) {
        const std::size_t end = path.find(':', begin);
        const std::string directory =
            path.substr(begin, end == std::string::npos ? std::string::npos
                                                       : end - begin);
        if (!directory.empty()) {
            const std::string candidate = directory + "/" + program;
            if (isExecutableFile(candidate)) {
                return candidate;
            }
        }
        if (end == std::string::npos) {
            break;
        }
        begin = end + 1;
    }
    return std::string();
}

// 执行外部命令：stdout/stderr 全部丢弃，仅在超时后 SIGKILL。
// 返回 0 表示退出码为 0；kCommandUnavailable 表示命令不在 PATH；
// 其它负值表示 fork/exec/超时等失败。父进程只做 waitpid 轮询，不做 Qt 事件循环。
int runExternalCommand(const QString& program, const QStringList& arguments) {
    const std::string executable = resolveExecutable(program.toStdString());
    if (executable.empty()) {
        return kCommandUnavailable;
    }

    // fork 之前把所有 argv 备好：子进程只允许 async-signal-safe 调用。
    std::vector<std::string> argvStrings;
    argvStrings.reserve(static_cast<std::size_t>(arguments.size()) + 1);
    argvStrings.push_back(executable);
    for (const QString& argument : arguments) {
        argvStrings.push_back(argument.toStdString());
    }
    std::vector<char*> argv;
    argv.reserve(argvStrings.size() + 1);
    for (std::string& item : argvStrings) {
        argv.push_back(const_cast<char*>(item.c_str()));
    }
    argv.push_back(nullptr);

    const pid_t childPid = ::fork();
    if (childPid < 0) {
        return -2;
    }
    if (childPid == 0) {
        const int nullFd = ::open("/dev/null", O_RDWR);
        if (nullFd >= 0) {
            ::dup2(nullFd, STDOUT_FILENO);
            ::dup2(nullFd, STDERR_FILENO);
            if (nullFd > STDERR_FILENO) {
                ::close(nullFd);
            }
        }
        ::execv(argv[0], argv.data());
        ::_exit(127);
    }

    int status = 0;
    int waitedMs = 0;
    while (true) {
        const pid_t result = ::waitpid(childPid, &status, WNOHANG);
        if (result == childPid) {
            break;
        }
        if (result < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -3;
        }
        if (waitedMs >= kExternalCommandTimeoutMs) {
            ::kill(childPid, SIGKILL);
            while (::waitpid(childPid, &status, 0) < 0 && errno == EINTR) {
            }
            return -4;
        }
        const struct timespec nap {0, kExternalCommandPollMs * 1000L * 1000L};
        ::nanosleep(&nap, nullptr);
        waitedMs += kExternalCommandPollMs;
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -5;
}

// ===== 桌面入口内容构造 =====

// 是否处于 kare 兼容容器部署：安装根存在且 /usr/bin/kare 可执行。
// 开发/原生安装场景不满足，从而保留模板里的 Exec（原生是 `hqvplayer %f`）。
bool isKareDeployed() {
    const QFileInfo installRoot(QString::fromLatin1(kKareInstallRoot));
    const QFileInfo kareBinary(QStringLiteral("/usr/bin/kare"));
    return installRoot.isDir() && kareBinary.isExecutable();
}

// 图标必须给绝对路径：宿主侧桌面环境不会去容器内的图标主题目录找。
// 找不到任何图标文件时返回空串，表示保留模板原值。
QString resolveIconValue() {
    // 顺序（0.6.0）：kare PNG(128) → 系统 PNG(128) → kare SVG → 系统 SVG。
    // 装 PNG 序列后必须把 PNG 提到第一优先级：宿主文件管理器/任务栏取 .desktop
    // 里的绝对路径，PNG 不需要 SVG 渲染器，命中率最高；SVG 仍作为兜底保留。
    const QFileInfo karePng(QString::fromLatin1(kKareIconPngPath));
    if (karePng.isFile()) {
        return QString::fromLatin1(kKareIconPngPath);
    }
    const QFileInfo systemPng(QString::fromLatin1(kSystemIconPngPath));
    if (systemPng.isFile()) {
        return QString::fromLatin1(kSystemIconPngPath);
    }
    const QFileInfo kareIcon(QString::fromLatin1(kKareIconPath));
    if (kareIcon.isFile()) {
        return QString::fromLatin1(kKareIconPath);
    }
    const QFileInfo systemIcon(QString::fromLatin1(kSystemIconPath));
    if (systemIcon.isFile()) {
        return QString::fromLatin1(kSystemIconPath);
    }
    return QString();
}

QString desiredExecValue(const QString& templateValue) {
    if (isKareDeployed()) {
        return QString::fromLatin1(kKareExec);
    }
    if (!templateValue.trimmed().isEmpty()) {
        return templateValue.trimmed();
    }
    return QString::fromLatin1(kDefaultDesktopExec);
}

// 分号列表（MimeType / 默认程序值）的解析与拼装：手工过滤空项，
// 避开 Qt 5.9 与 Qt 5.15 之间 SkipEmptyParts 枚举的兼容差异。
QStringList splitSemicolonList(const QString& value) {
    QStringList tokens;
    const QStringList raw = value.split(QLatin1Char(';'));
    for (const QString& token : raw) {
        const QString trimmed = token.trimmed();
        if (!trimmed.isEmpty()) {
            tokens.append(trimmed);
        }
    }
    return tokens;
}

QString joinSemicolonList(const QStringList& tokens) {
    QString joined;
    for (const QString& token : tokens) {
        joined += token;
        joined += QLatin1Char(';');
    }
    return joined;
}

// 把模板改写成目标内容：Exec 改成宿主可执行命令、Icon 改成绝对路径、
// MimeType 保证含 video/x-dav 与 video/dav；其余行原样保留（含中文注释与分类）。
QString buildDesktopContent(const QString& templateText) {
    QString normalized = templateText;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    QStringList lines = normalized.split(QLatin1Char('\n'));
    while (!lines.isEmpty() && lines.last().trimmed().isEmpty()) {
        lines.removeLast();
    }

    QString templateExec;
    for (const QString& line : lines) {
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QStringLiteral("Exec="))) {
            templateExec = trimmed.mid(5);
            break;
        }
    }
    const QString execValue = desiredExecValue(templateExec);
    const QString iconValue = resolveIconValue();

    bool sawDesktopEntry = false;
    bool sawExec = false;
    bool sawIcon = false;
    bool sawMimeType = false;
    QStringList output;
    output.reserve(lines.size() + 4);

    for (const QString& line : lines) {
        const QString trimmed = line.trimmed();
        if (trimmed == QStringLiteral("[Desktop Entry]")) {
            sawDesktopEntry = true;
            output.append(trimmed);
        } else if (trimmed.startsWith(QStringLiteral("Exec="))) {
            sawExec = true;
            output.append(QStringLiteral("Exec=") + execValue);
        } else if (trimmed.startsWith(QStringLiteral("Icon="))) {
            sawIcon = true;
            output.append(QStringLiteral("Icon=") +
                          (iconValue.isEmpty() ? trimmed.mid(5) : iconValue));
        } else if (trimmed.startsWith(QStringLiteral("MimeType="))) {
            sawMimeType = true;
            QStringList tokens = splitSemicolonList(trimmed.mid(9));
            const QStringList required = {QStringLiteral("video/x-dav"),
                                          QStringLiteral("video/dav")};
            for (const QString& mime : required) {
                if (!tokens.contains(mime)) {
                    tokens.append(mime);
                }
            }
            output.append(QStringLiteral("MimeType=") + joinSemicolonList(tokens));
        } else {
            output.append(line);
        }
    }

    // 模板缺组头或缺关键行时补齐，保证产物始终可用。
    if (!sawDesktopEntry) {
        output.prepend(QStringLiteral("[Desktop Entry]"));
    }
    QStringList missing;
    if (!sawExec) {
        missing.append(QStringLiteral("Exec=") + execValue);
    }
    if (!sawIcon) {
        missing.append(QStringLiteral("Icon=") +
                       (iconValue.isEmpty() ? QStringLiteral("hqvplayer") : iconValue));
    }
    if (!sawMimeType) {
        missing.append(QStringLiteral("MimeType=video/x-dav;video/dav;"));
    }
    if (!missing.isEmpty()) {
        const int entryIndex = output.indexOf(QStringLiteral("[Desktop Entry]"));
        const int insertAt = (entryIndex >= 0) ? entryIndex + 1 : 0;
        for (int offset = 0; offset < missing.size(); ++offset) {
            output.insert(insertAt + offset, missing.at(offset));
        }
    }

    QString content = output.join(QLatin1Char('\n'));
    if (!content.endsWith(QLatin1Char('\n'))) {
        content += QLatin1Char('\n');
    }
    return content;
}

// 依次在 XDG_DATA_DIRS、系统路径、kare 导出路径中查找桌面入口模板。
QString loadDesktopTemplate(MimeRegistrationReport& report) {
    const QString suffix = QStringLiteral("/applications/hqvplayer.desktop");
    QStringList candidates;

    const char* dataDirsEnv = std::getenv("XDG_DATA_DIRS");
    const QString dataDirs =
        (dataDirsEnv != nullptr && dataDirsEnv[0] != '\0')
            ? QString::fromLocal8Bit(dataDirsEnv)
            : QStringLiteral("/usr/local/share:/usr/share");
    const QStringList entries = dataDirs.split(QLatin1Char(':'));
    for (const QString& entry : entries) {
        const QString trimmed = entry.trimmed();
        if (!trimmed.isEmpty()) {
            candidates.append(trimmed + suffix);
        }
    }
    // 显式兜底：默认搜索路径与 kare 兼容容器的导出路径。
    candidates.append(QStringLiteral("/usr/share/applications/hqvplayer.desktop"));
    candidates.append(
        QStringLiteral("/opt/kare/usr/share/applications/hqvplayer.desktop"));

    QStringList uniqueCandidates;
    for (const QString& candidate : candidates) {
        if (!uniqueCandidates.contains(candidate)) {
            uniqueCandidates.append(candidate);
        }
    }

    for (const QString& candidate : uniqueCandidates) {
        QString text;
        if (readTextFile(candidate, text) && !text.trimmed().isEmpty()) {
            report.notes.push_back("桌面入口模板：" + candidate.toStdString());
            return text;
        }
    }
    report.notes.push_back("未找到安装期桌面入口模板，使用内置兜底模板");
    return QString::fromUtf8(kBuiltinDesktopTemplate);
}

// ===== mimeapps.list 更新（必须保留原有条目与段结构） =====

bool defaultValueMatches(const QString& rawValue, const QString& desired) {
    const QStringList tokens = splitSemicolonList(rawValue);
    return !tokens.isEmpty() && tokens.first() == desired;
}

// 返回更新后的整文件内容；changed 表示是否真的需要写回。
// 只在 [Default Applications] 段内动 video/x-dav 与 video/dav 两行，
// 其它键、其它段（含 [Added Associations]、peony/qaxbrowser 等条目）逐行原样保留。
QString buildMimeAppsContent(const QString& existingText, bool& changed) {
    const QString desired = QString::fromLatin1(kDesktopFileName);
    const QStringList required = {QStringLiteral("video/x-dav"),
                                  QStringLiteral("video/dav")};
    changed = false;

    QString normalized = existingText;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    QStringList lines;
    if (!normalized.isEmpty()) {
        lines = normalized.split(QLatin1Char('\n'));
        while (!lines.isEmpty() && lines.last().trimmed().isEmpty()) {
            lines.removeLast();
        }
    }

    // 定位 [Default Applications] 段：段首行索引 + 段结束索引（下一个段头或末行）。
    int sectionStart = -1;
    int sectionEnd = lines.size();
    for (int index = 0; index < lines.size(); ++index) {
        const QString trimmed = lines.at(index).trimmed();
        if (!trimmed.startsWith(QLatin1Char('['))) {
            continue;
        }
        if (trimmed == QLatin1String(kDefaultApplicationsSection)) {
            sectionStart = index;
        } else if (sectionStart >= 0) {
            sectionEnd = index;
            break;
        }
    }

    QStringList handled;
    if (sectionStart >= 0) {
        for (int index = sectionStart + 1; index < sectionEnd; ++index) {
            const QString line = lines.at(index);
            const int separator = line.indexOf(QLatin1Char('='));
            if (separator <= 0) {
                continue;
            }
            const QString key = line.left(separator).trimmed();
            if (!required.contains(key)) {
                continue;
            }
            handled.append(key);
            const QString value = line.mid(separator + 1).trimmed();
            if (!defaultValueMatches(value, desired)) {
                lines[index] = key + QLatin1Char('=') + desired;
                changed = true;
            }
        }
    }

    QStringList missing;
    for (const QString& mime : required) {
        if (!handled.contains(mime)) {
            missing.append(mime + QLatin1Char('=') + desired);
        }
    }
    if (!missing.isEmpty()) {
        changed = true;
        if (sectionStart >= 0) {
            // 插在段末最后一个非空行之后：若段尾本来有分隔空行，
            // 把新键插到空行之前，保持"[段内容] + 空行 + [下一个段]"的原有视觉结构。
            int insertAt = sectionEnd;
            while (insertAt - 1 > sectionStart &&
                   lines.at(insertAt - 1).trimmed().isEmpty()) {
                --insertAt;
            }
            for (int offset = 0; offset < missing.size(); ++offset) {
                lines.insert(insertAt + offset, missing.at(offset));
            }
        } else {
            // 文件里没有该段：末尾追加新段，绝不改动已有段任何一行。
            if (!lines.isEmpty()) {
                lines.append(QString());
            }
            lines.append(QString::fromLatin1(kDefaultApplicationsSection));
            lines.append(missing);
        }
    }

    QString content = lines.join(QLatin1Char('\n'));
    if (!content.endsWith(QLatin1Char('\n'))) {
        content += QLatin1Char('\n');
    }
    return content;
}

// ===== 数据库状态探测（O(1)，避免每次启动都扫 globs2） =====

// update-mime-database 会为每个类型生成 <mime-root>/video/x-dav.xml；
// 该文件存在且不早于源 XML 即视为缓存已刷新。
bool mimeDatabaseKnowsDav(const QString& mimeRoot) {
    const QFileInfo packageFile(mimeRoot +
                                QStringLiteral("/packages/hqvplayer.xml"));
    if (!packageFile.isFile()) {
        return false;
    }
    const QFileInfo generated(mimeRoot + QStringLiteral("/video/x-dav.xml"));
    if (!generated.isFile()) {
        return false;
    }
    return generated.lastModified() >= packageFile.lastModified();
}

// update-desktop-database 生成的 mimeinfo.cache 里有 video/x-dav=hqvplayer.desktop 即视为已刷新。
bool desktopDatabaseKnowsDav(const QString& applicationsDir) {
    QString cache;
    if (!readTextFile(applicationsDir + QStringLiteral("/mimeinfo.cache"), cache)) {
        return false;
    }
    return cache.contains(QStringLiteral("video/x-dav=") +
                          QLatin1String(kDesktopFileName));
}

QString buildMarkerContent(const QString& version) {
    return QStringLiteral("hqvplayer %1 用户级 .dav MIME 注册完成于 %2\n")
        .arg(version,
             QDateTime::currentDateTime().toString(Qt::ISODate));
}

// 单行摘要：仅在确实做了动作或失败时输出，绝不打扰用户。
void logSummary(const MimeRegistrationReport& report) {
    if (report.alreadyRegistered) {
        return;
    }
    const auto state = [](bool written, bool refreshed) {
        if (written) {
            return std::string("写入");
        }
        return refreshed ? std::string("刷新") : std::string("已就绪");
    };
    std::string failures;
    for (const std::string& note : report.notes) {
        if (note.find("失败") != std::string::npos ||
            note.find("退出码") != std::string::npos ||
            note.find("不在 PATH") != std::string::npos) {
            failures += failures.empty() ? note : ("；" + note);
        }
    }
    std::cerr << kLogPrefix << " .dav MIME 注册：mime-xml="
              << state(report.mimePackageWritten, report.mimeDatabaseRefreshed)
              << "，desktop="
              << state(report.desktopEntryWritten,
                       report.desktopDatabaseRefreshed)
              << "，mimeapps=" << (report.mimeAppsUpdated ? "写入" : "已就绪");
    if (!failures.empty()) {
        std::cerr << "，失败：" << failures;
    }
    std::cerr << "\n";
}

}  // namespace

std::string applicationVersion() { return std::string(XC_APP_VERSION); }

MimeRegistrationReport ensureDavMimeRegistered() {
    MimeRegistrationReport report;
    try {
        const QString dataHome = genericDataHome();
        const QString configHome = genericConfigHome();
        const QString mimeRoot = dataHome + QStringLiteral("/mime");
        const QString packageDir = mimeRoot + QStringLiteral("/packages");
        const QString xmlPath = packageDir + QStringLiteral("/hqvplayer.xml");
        const QString applicationsDir = dataHome + QStringLiteral("/applications");
        const QString desktopPath =
            applicationsDir + QStringLiteral("/hqvplayer.desktop");
        const QString mimeAppsPath = configHome + QStringLiteral("/mimeapps.list");
        const QString version = QString::fromStdString(applicationVersion());
        const QString markerPath =
            packageDir + QStringLiteral("/.hqvplayer-") + version;

        const QString desiredXml = QString::fromUtf8(kMimePackageXml);
        const QString desiredDesktop = buildDesktopContent(loadDesktopTemplate(report));

        QString existingXml;
        const bool xmlOk = readTextFile(xmlPath, existingXml) &&
                           existingXml == desiredXml;
        QString existingDesktop;
        const bool desktopOk = readTextFile(desktopPath, existingDesktop) &&
                               existingDesktop == desiredDesktop;
        QString existingMimeApps;
        const bool mimeAppsExisted = readTextFile(mimeAppsPath, existingMimeApps);
        bool mimeAppsChanged = false;
        const QString desiredMimeApps =
            buildMimeAppsContent(existingMimeApps, mimeAppsChanged);
        const bool mimeAppsOk = mimeAppsExisted && !mimeAppsChanged;
        const bool mimeDbOk = mimeDatabaseKnowsDav(mimeRoot);
        const bool desktopDbOk = desktopDatabaseKnowsDav(applicationsDir);
        const bool markerOk = QFileInfo::exists(markerPath);

        // 快速路径：三个文件与两个缓存全部就绪 + 标记文件在，直接返回（不写、不 fork）。
        if (xmlOk && desktopOk && mimeAppsOk && mimeDbOk && desktopDbOk &&
            markerOk) {
            report.alreadyRegistered = true;
            return report;
        }

        // ---- 1) MIME 类型定义 ----
        if (!xmlOk) {
            if (writeTextFile(xmlPath, desiredXml)) {
                report.mimePackageWritten = true;
            } else {
                report.notes.push_back("写入失败：" + xmlPath.toStdString());
            }
        }
        if (report.mimePackageWritten || !mimeDbOk) {
            const int exitCode =
                runExternalCommand(QStringLiteral("update-mime-database"),
                                   {mimeRoot});
            report.mimeDatabaseRefreshed = (exitCode == 0);
            if (exitCode == kCommandUnavailable) {
                report.notes.push_back("update-mime-database 不在 PATH（跳过）");
            } else if (exitCode != 0) {
                report.notes.push_back("update-mime-database 退出码 " +
                                       std::to_string(exitCode));
            }
        }

        // ---- 2) 桌面入口 ----
        if (!desktopOk) {
            if (writeTextFile(desktopPath, desiredDesktop)) {
                report.desktopEntryWritten = true;
            } else {
                report.notes.push_back("写入失败：" + desktopPath.toStdString());
            }
        }
        if (report.desktopEntryWritten || !desktopDbOk) {
            const int exitCode =
                runExternalCommand(QStringLiteral("update-desktop-database"),
                                   {applicationsDir});
            report.desktopDatabaseRefreshed = (exitCode == 0);
            if (exitCode == kCommandUnavailable) {
                report.notes.push_back("update-desktop-database 不在 PATH（跳过）");
            } else if (exitCode != 0) {
                report.notes.push_back("update-desktop-database 退出码 " +
                                       std::to_string(exitCode));
            }
        }

        // ---- 3) 默认关联 ----
        if (mimeAppsChanged) {
            if (writeTextFile(mimeAppsPath, desiredMimeApps)) {
                report.mimeAppsUpdated = true;
            } else {
                report.notes.push_back("写入失败：" + mimeAppsPath.toStdString());
            }
        }

        // ---- 4) 标记文件：文件级状态正确即落盘，用于证明"第二次启动不再重做" ----
        const bool filesOk =
            (xmlOk || report.mimePackageWritten) &&
            (desktopOk || report.desktopEntryWritten) &&
            (mimeAppsOk || report.mimeAppsUpdated);
        if (filesOk) {
            if (!writeTextFile(markerPath, buildMarkerContent(version))) {
                report.notes.push_back("写入失败：" + markerPath.toStdString());
            }
        }

        logSummary(report);
    } catch (...) {
        // 任何意外（内存不足、Qt 内部异常）都不允许影响播放器启动。
        std::cerr << kLogPrefix << " .dav MIME 注册被跳过（内部异常）\n";
    }
    return report;
}

}  // namespace xc::app
