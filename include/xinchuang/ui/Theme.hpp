#pragma once

#include <QColor>
#include <QString>

class QApplication;

namespace xc::ui {

// 全局主题令牌（0.6.0）。
//
// 设计约束（Qt 5.9.5 交付版 QSS 能力子集）：
//   * 不支持 CSS 变量、box-shadow、transform、filter、::before/::after、transition；
//   * 因此 qss 文件里只写 @token 占位，安装时由 Theme 做一次文本替换；
//   * 所有色值/圆角/字号只能来自本结构体，控件里禁止写字面量色值。
struct ThemeTokens {
    // ---- 底色 ----
    QColor bgWindow;      // #1A1A1C  gutter / 面板外底色
    QColor bgTitleBar;    // #222224  标题栏
    QColor bgSidePanel;   // #28282A  侧栏圆角卡片
    QColor bgControlBar;  // #242426  控制栏
    QColor bgVideo;       // #0E0E0E  视频区
    // ---- 列表条目 ----
    QColor bgItem;        // #1F1F21  普通条目
    QColor bgItemHover;   // #2A2A2C  条目 hover
    QColor bgItemActive;  // #CFCFD1  当前播放条目
    QColor textItem;         // #E8E8EA
    QColor textItemActive;   // #1F1F21
    // ---- 文字 ----
    QColor textPrimary;    // #E8E8EA
    QColor textSecondary;  // #9A9A9C
    QColor textMuted;      // #7A7A7C
    // ---- 线与轨道 ----
    QColor border;       // #2B2C2F 窗口 1px 边框
    QColor divider;      // #2D2D2D 控制栏顶部分隔线
    QColor trackIdle;    // #3A3A3C
    QColor trackPlayed;  // #F2F3F5
    QColor handle;       // #FFFFFF
    // ---- 图标与按钮 ----
    QColor iconIdle;       // #C9C9CB
    QColor iconHover;      // #FFFFFF
    QColor btnPill;        // #3A3A3C 播放圆底 / 徽标底
    QColor btnPillHover;   // #4A4A4C
    QColor closeHover;     // #E8112D 关闭按钮 hover 底
    QColor openBtnBg;      // rgba(58,58,60,0.85) 中央打开按钮
    QColor openBtnText;    // #E8E8EA
    QColor badgeBg;        // #3A3A3C 分辨率徽标底
    QColor badgeText;      // #C9C9CB
    // ---- 尺寸 ----
    int windowRadius = 16;
    int panelRadius = 10;
    int itemRadius = 8;
    int titleBarHeight = 44;
    int controlBarHeight = 112;
    int sidePanelWidth = 308;
    int resizeBand = 6;
    int iconSizeSmall = 16;
    int iconSizeNormal = 20;
    int iconSizeControl = 22;
    int playButtonSize = 44;
    int itemHeight = 44;
    int itemSpacing = 6;
    // ---- 字号 ----
    int fontSizeTitle = 15;
    int fontSizeBody = 13;
    int fontSizeSmall = 11;
    // 运行时探测的字体族（Noto Sans CJK SC → WenQuanYi → DejaVu），空表示用系统默认。
    QString fontFamily;
};

// 主题安装器：唯一的 setStyleSheet 调用点（工程约束 C5）。
class Theme {
public:
    // 全局令牌（首次调用时完成字体族探测）。
    static const ThemeTokens& tokens();
    // 读取 qss（qrc → $XC_THEME_PATH → 源码树），替换 @token，写入 QApplication。
    static void install(QApplication* app);
    // 纯函数：返回替换后的完整 qss，可被自测直接断言（不含残留 '@'）。
    static QString styleSheet();
    // 按令牌名取色（支持 "bgItemActive" 或 "@bgItemActive"），未知返回无效 QColor。
    static QColor color(const char* tokenName);
};

}  // namespace xc::ui
