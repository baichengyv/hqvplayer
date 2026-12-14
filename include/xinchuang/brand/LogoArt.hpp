#pragma once

#include <QColor>
#include <QPixmap>
#include <QRectF>

class QPainter;

namespace xc::brand {

// 品牌 Logo：一份程序化绘制代码产出所有产物（窗口图标 / 关于框 / 桌面 PNG 序列）。
//
// 为什么不是 SVG：交付 Qt 5.9.5 没有 QtSvg 模块与 qsvg 图片插件，
// 本机也没有 rsvg-convert / inkscape / cairosvg；
// resources/brand/hqvplayer.svg 只是设计真源与打包输入，运行期一律用本函数重绘。
// 数值来自设计稿 1824×1824 的实测（架构文档 §2.3），viewBox 归一化到 0..1。
//
// rect：目标绘制区域（正方形）；withTile=true 画圆角底 + 渐变环 + 白 H + 银斜线。
void paintLogo(QPainter& painter, const QRectF& rect, bool withTile = true);

// 光栅化：要求 QGuiApplication 已存在（QPainter 画到 QImage，不依赖平台插件）。
QPixmap renderLogo(int px, bool withTile = true);

}  // namespace xc::brand
