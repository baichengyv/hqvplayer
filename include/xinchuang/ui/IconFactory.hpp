#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QRectF>

class QPainter;

namespace xc::ui {

// 图标字形表（24×24 设计网格，stroke-width 2，圆头端点）。
// 线性字形用描边描述；实心字形（Play / Pause / Stop / PrevItem 等）用填充路径描述。
// 全部用 QPainterPath 描述 —— 交付 Qt 5.9.5 没有 QtSvg / qsvg 插件，
// 任何 "QIcon(\":/x.svg\")" 的方案在目标机都会得到空图标。
enum class Glyph {
    PrevFrame,
    Play,
    Pause,
    NextFrame,
    Stop,
    PrevItem,
    NextItem,
    VolumeHigh,
    VolumeLow,
    VolumeMute,
    FullscreenEnter,
    FullscreenExit,
    Playlist,
    Pip,
    More,
    Folder,
    AddFile,
    FileEntry,
    ChevronDown,
    WinMinimize,
    WinMaximize,
    WinRestore,
    WinClose,
    // 0.7.0：播放列表条目 / 侧栏头部的「移除」字形。
    // 追加在枚举末尾：既有的 static_cast<int>(glyph) 缓存键取值保持不变。
    Remove
};

// 图标工厂：矢量绘制 + 三态着色 + 缓存。
class IconFactory {
public:
    // idle/hover/on 三态各画一张 pixmap 装进 QIcon（QIcon::Normal/Active/Selected）。
    // QAbstractButton 悬停时自动取 Active mode，因此不需要 QSS 也能换色。
    static QIcon icon(Glyph glyph, int px, const QColor& idle, const QColor& hover,
                      const QColor& on);
    // 单色 pixmap（按 dpr 缩放，px 为逻辑像素）。
    static QPixmap pixmap(Glyph glyph, int px, const QColor& color, qreal dpr = 1.0);
    // 直接画到任意 painter（标题栏/徽标等自绘控件用）。
    static void paintGlyph(QPainter& painter, Glyph glyph, const QRectF& box,
                           const QColor& color);
};

}  // namespace xc::ui
