#include "xinchuang/ui/Theme.hpp"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFont>
#include <QFontDatabase>
#include <QStringList>
#include <QVector>

#include <cstdlib>

namespace xc::ui {
namespace {

// 令牌条目：名字不带 '@'，值由 QColor 统一生成（含 alpha 时输出 rgba()）。
struct ColorToken {
    const char* name;
    const QColor* color;
};

QString colorToCss(const QColor& color) {
    if (!color.isValid()) {
        return QStringLiteral("#000000");
    }
    if (color.alpha() >= 255) {
        return color.name(QColor::HexRgb).toUpper();
    }
    // QSS 只认 rgba()，不接受 #RRGGBBAA。
    return QStringLiteral("rgba(%1,%2,%3,%4)")
        .arg(color.red())
        .arg(color.green())
        .arg(color.blue())
        .arg(QString::number(color.alphaF(), 'f', 2));
}

// 字体族探测：银河麒麟桌面常见 Noto / 文泉驿，容器里可能只有 DejaVu。
QString probeFontFamily() {
    const QStringList candidates = {
        QStringLiteral("Noto Sans CJK SC"), QStringLiteral("Noto Sans SC"),
        QStringLiteral("Source Han Sans SC"), QStringLiteral("WenQuanYi Micro Hei"),
        QStringLiteral("WenQuanYi Zen Hei"), QStringLiteral("DejaVu Sans")};
    QFontDatabase database;
    const QStringList families = database.families();
    for (const QString& candidate : candidates) {
        if (families.contains(candidate)) {
            return candidate;
        }
    }
    return QString();
}

void fillTokens(ThemeTokens* tokens) {
    // 取值来源：设计稿 ImageMagick 实测（架构文档 §2.2），不要凭记忆改。
    tokens->bgWindow = QColor(0x1A, 0x1A, 0x1C);
    tokens->bgTitleBar = QColor(0x22, 0x22, 0x24);
    tokens->bgSidePanel = QColor(0x28, 0x28, 0x2A);
    tokens->bgControlBar = QColor(0x24, 0x24, 0x26);
    tokens->bgVideo = QColor(0x0E, 0x0E, 0x0E);
    tokens->bgItem = QColor(0x1F, 0x1F, 0x21);
    tokens->bgItemHover = QColor(0x2A, 0x2A, 0x2C);
    tokens->bgItemActive = QColor(0xCF, 0xCF, 0xD1);
    tokens->textItem = QColor(0xE8, 0xE8, 0xEA);
    tokens->textItemActive = QColor(0x1F, 0x1F, 0x21);
    tokens->textPrimary = QColor(0xE8, 0xE8, 0xEA);
    tokens->textSecondary = QColor(0x9A, 0x9A, 0x9C);
    tokens->textMuted = QColor(0x7A, 0x7A, 0x7C);
    tokens->border = QColor(0x2B, 0x2C, 0x2F);
    tokens->divider = QColor(0x2D, 0x2D, 0x2D);
    tokens->trackIdle = QColor(0x3A, 0x3A, 0x3C);
    tokens->trackPlayed = QColor(0xF2, 0xF3, 0xF5);
    tokens->handle = QColor(0xFF, 0xFF, 0xFF);
    tokens->iconIdle = QColor(0xC9, 0xC9, 0xCB);
    tokens->iconHover = QColor(0xFF, 0xFF, 0xFF);
    tokens->btnPill = QColor(0x3A, 0x3A, 0x3C);
    tokens->btnPillHover = QColor(0x4A, 0x4A, 0x4C);
    tokens->closeHover = QColor(0xE8, 0x11, 0x2D);
    tokens->openBtnBg = QColor(58, 58, 60, 217);  // rgba(58,58,60,0.85)
    tokens->openBtnText = QColor(0xE8, 0xE8, 0xEA);
    tokens->badgeBg = QColor(0x3A, 0x3A, 0x3C);
    tokens->badgeText = QColor(0xC9, 0xC9, 0xCB);

    tokens->windowRadius = 16;
    tokens->panelRadius = 10;
    tokens->itemRadius = 8;
    tokens->titleBarHeight = 44;
    tokens->controlBarHeight = 112;
    tokens->sidePanelWidth = 308;
    tokens->resizeBand = 6;
    tokens->iconSizeSmall = 16;
    tokens->iconSizeNormal = 20;
    tokens->iconSizeControl = 22;
    tokens->playButtonSize = 44;
    tokens->itemHeight = 44;
    tokens->itemSpacing = 6;
    tokens->fontSizeTitle = 15;
    tokens->fontSizeBody = 13;
    tokens->fontSizeSmall = 11;
    tokens->fontFamily = probeFontFamily();
}

ThemeTokens& mutableTokens() {
    static ThemeTokens tokens;
    static bool initialized = false;
    if (!initialized) {
        fillTokens(&tokens);
        initialized = true;
    }
    return tokens;
}

// 读取顺序：qrc → $XC_THEME_PATH → 源码树/安装目录相对路径。
// 探针程序（hqvplayer-dnd-probe）与开发构建都能拿到同一份 qss。
QString readStyleSheetSource() {
    QFile resource(QStringLiteral(":/theme/theme.qss"));
    if (resource.exists() && resource.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QString text = QString::fromUtf8(resource.readAll());
        resource.close();
        if (!text.isEmpty()) {
            return text;
        }
    }
    const char* envPath = std::getenv("XC_THEME_PATH");
    if (envPath != nullptr && envPath[0] != '\0') {
        QFile file(QString::fromLocal8Bit(envPath));
        if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QString text = QString::fromUtf8(file.readAll());
            file.close();
            if (!text.isEmpty()) {
                return text;
            }
        }
    }
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList relativeCandidates = {
        QStringLiteral("../../../resources/theme/theme.qss"),
        QStringLiteral("../../resources/theme/theme.qss"),
        QStringLiteral("../resources/theme/theme.qss"),
        QStringLiteral("resources/theme/theme.qss"),
        QStringLiteral("../share/hqvplayer/theme.qss"),
    };
    for (const QString& relative : relativeCandidates) {
        const QString candidate = QDir(appDir).absoluteFilePath(relative);
        QFile file(candidate);
        if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QString text = QString::fromUtf8(file.readAll());
            file.close();
            if (!text.isEmpty()) {
                return text;
            }
        }
    }
    // 极端兜底：只保证界面可读，不追求还原度。
    return QStringLiteral(
        "QWidget { color: #E8E8EA; font-size: 13px; }\n"
        "QMainWindow#mainWindow, QWidget#centralWidget { background: #1A1A1C; }\n"
        "QWidget#titleBar { background: #222224; }\n"
        "QWidget#controlBar { background: #242426; }\n"
        "QWidget#videoStage, QWidget#videoSurface { background: #0E0E0E; }\n");
}

}  // namespace

const ThemeTokens& Theme::tokens() { return mutableTokens(); }

QString Theme::styleSheet() {
    QString qss = readStyleSheetSource();
    const ThemeTokens& t = mutableTokens();
    const QString font = t.fontFamily.isEmpty() ? QStringLiteral("sans-serif")
                                                : t.fontFamily;

    // 颜色令牌（single source of truth: ThemeTokens → CSS）。
    const QVector<ColorToken> colorTokens = {
        {"bgWindow", &t.bgWindow},
        {"bgTitleBar", &t.bgTitleBar},
        {"bgSidePanel", &t.bgSidePanel},
        {"bgControlBar", &t.bgControlBar},
        {"bgVideo", &t.bgVideo},
        {"bgItemHover", &t.bgItemHover},
        {"bgItemActive", &t.bgItemActive},
        {"bgItem", &t.bgItem},
        {"textItemActive", &t.textItemActive},
        {"textItem", &t.textItem},
        {"textPrimary", &t.textPrimary},
        {"textSecondary", &t.textSecondary},
        {"textMuted", &t.textMuted},
        {"border", &t.border},
        {"divider", &t.divider},
        {"trackIdle", &t.trackIdle},
        {"trackPlayed", &t.trackPlayed},
        {"handle", &t.handle},
        {"iconIdle", &t.iconIdle},
        {"iconHover", &t.iconHover},
        {"btnPillHover", &t.btnPillHover},
        {"btnPill", &t.btnPill},
        {"closeHover", &t.closeHover},
        {"openBtnBg", &t.openBtnBg},
        {"openBtnText", &t.openBtnText},
        {"badgeBg", &t.badgeBg},
        {"badgeText", &t.badgeText},
        {"rWindow", nullptr},
        {"rPanel", nullptr},
        {"rItem", nullptr},
        {"fsTitle", nullptr},
        {"fsBody", nullptr},
        {"fsSmall", nullptr},
        {"fontUi", nullptr},
    };

    for (const ColorToken& token : colorTokens) {
        const QString placeholder = QStringLiteral("@") + QString::fromLatin1(token.name);
        QString value;
        if (token.color != nullptr) {
            value = colorToCss(*token.color);
        } else {
            const QString name = QString::fromLatin1(token.name);
            if (name == QStringLiteral("rWindow")) {
                value = QStringLiteral("%1px").arg(t.windowRadius);
            } else if (name == QStringLiteral("rPanel")) {
                value = QStringLiteral("%1px").arg(t.panelRadius);
            } else if (name == QStringLiteral("rItem")) {
                value = QStringLiteral("%1px").arg(t.itemRadius);
            } else if (name == QStringLiteral("fsTitle")) {
                value = QStringLiteral("%1px").arg(t.fontSizeTitle);
            } else if (name == QStringLiteral("fsBody")) {
                value = QStringLiteral("%1px").arg(t.fontSizeBody);
            } else if (name == QStringLiteral("fsSmall")) {
                value = QStringLiteral("%1px").arg(t.fontSizeSmall);
            } else if (name == QStringLiteral("fontUi")) {
                value = font;
            }
        }
        qss.replace(placeholder, value);
    }
    return qss;
}

void Theme::install(QApplication* app) {
    const ThemeTokens& t = mutableTokens();
    if (app != nullptr) {
        QFont font = app->font();
        if (!t.fontFamily.isEmpty()) {
            font.setFamily(t.fontFamily);
        }
        font.setPixelSize(t.fontSizeBody);
        app->setFont(font);
        // 唯一允许的 setStyleSheet 调用点（工程约束 C5）。
        app->setStyleSheet(styleSheet());
    }
}

QColor Theme::color(const char* tokenName) {
    if (tokenName == nullptr) {
        return QColor();
    }
    QString name = QString::fromLatin1(tokenName);
    if (name.startsWith(QLatin1Char('@'))) {
        name.remove(0, 1);
    }
    const ThemeTokens& t = mutableTokens();
    const QVector<ColorToken> colorTokens = {
        {"bgWindow", &t.bgWindow},
        {"bgTitleBar", &t.bgTitleBar},
        {"bgSidePanel", &t.bgSidePanel},
        {"bgControlBar", &t.bgControlBar},
        {"bgVideo", &t.bgVideo},
        {"bgItemHover", &t.bgItemHover},
        {"bgItemActive", &t.bgItemActive},
        {"bgItem", &t.bgItem},
        {"textItemActive", &t.textItemActive},
        {"textItem", &t.textItem},
        {"textPrimary", &t.textPrimary},
        {"textSecondary", &t.textSecondary},
        {"textMuted", &t.textMuted},
        {"border", &t.border},
        {"divider", &t.divider},
        {"trackIdle", &t.trackIdle},
        {"trackPlayed", &t.trackPlayed},
        {"handle", &t.handle},
        {"iconIdle", &t.iconIdle},
        {"iconHover", &t.iconHover},
        {"btnPillHover", &t.btnPillHover},
        {"btnPill", &t.btnPill},
        {"closeHover", &t.closeHover},
        {"openBtnBg", &t.openBtnBg},
        {"openBtnText", &t.openBtnText},
        {"badgeBg", &t.badgeBg},
        {"badgeText", &t.badgeText},
    };
    for (const ColorToken& token : colorTokens) {
        if (name == QString::fromLatin1(token.name)) {
            return *token.color;
        }
    }
    return QColor();
}

}  // namespace xc::ui
