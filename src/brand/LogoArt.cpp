#include "xinchuang/brand/LogoArt.hpp"

#include <QBrush>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPointF>
#include <QRectF>

#include <cmath>

namespace xc::brand {
namespace {

// 设计稿实测（1824×1824 归一化）——改动前请先重新采样，不要凭观感调。
constexpr double kTileRadius = 0.106;      // 圆角 193/1824 = 10.6%（不是 18–20%）
constexpr double kRingCenterX = 0.493;     // (900,890)/1824
constexpr double kRingCenterY = 0.488;
constexpr double kRingOuterR = 0.254;      // 926–931 外径的一半
constexpr double kRingInnerR = 0.163;      // 外径 - 环厚 166
constexpr double kGapStartDeg = 33.0;      // 屏幕坐标，0°=3 点方向，顺时针
constexpr double kGapEndDeg = 66.0;
constexpr double kHWidth = 0.164;          // H 总宽
constexpr double kHHeight = 0.143;         // H 总高
constexpr double kHStroke = 0.042;         // 字干粗
constexpr double kTailWidth = 0.052;

QPointF toPoint(const QRectF& rect, double nx, double ny) {
    return QPointF(rect.left() + rect.width() * nx, rect.top() + rect.height() * ny);
}

QRectF squareAt(const QRectF& rect, double cx, double cy, double half) {
    const QPointF center = toPoint(rect, cx, cy);
    const double r = rect.width() * half;
    return QRectF(center.x() - r, center.y() - r, r * 2.0, r * 2.0);
}

// 环带：用 QPen 画圆弧，画笔宽度 = 外径-内径，FlatCap 让缺口边缘是整齐的径向切面。
void paintRing(QPainter* painter, const QRectF& rect) {
    const double midR = (kRingOuterR + kRingInnerR) * 0.5;
    const double ringWidth = (kRingOuterR - kRingInnerR) * rect.width();
    const QRectF arcRect = squareAt(rect, kRingCenterX, kRingCenterY, midR);

    QLinearGradient gradient(toPoint(rect, 0.22, 0.24), toPoint(rect, 0.80, 0.62));
    gradient.setColorAt(0.00, QColor(0x14, 0x36, 0x76));
    gradient.setColorAt(0.28, QColor(0x1A, 0x5C, 0x9E));
    gradient.setColorAt(0.55, QColor(0x24, 0x90, 0xCC));
    gradient.setColorAt(0.82, QColor(0x3E, 0xDC, 0xE4));
    gradient.setColorAt(1.00, QColor(0x48, 0xE1, 0xEB));

    QPen pen(QBrush(gradient), ringWidth);
    pen.setCapStyle(Qt::FlatCap);
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);

    // 屏幕角 φ（顺时针）→ Qt 角 = -φ（逆时针，单位 1/16 度）。
    // 从缺口末端 66° 顺时针补满到缺口起点 33°（扫 327°）。
    const double startDeg = -kGapEndDeg;
    const double spanDeg = -(360.0 - (kGapEndDeg - kGapStartDeg));
    painter->drawArc(arcRect, static_cast<int>(std::lround(startDeg * 16.0)),
                     static_cast<int>(std::lround(spanDeg * 16.0)));

    // 下半段压回中蓝，让「右亮、下中」的观感与设计稿一致。
    QPen shadePen(QColor(0x27, 0x9A, 0xD0, 140), ringWidth);
    shadePen.setCapStyle(Qt::FlatCap);
    painter->setPen(shadePen);
    painter->drawArc(arcRect, static_cast<int>(std::lround(-170.0 * 16.0)),
                     static_cast<int>(std::lround(70.0 * 16.0)));
}

// 白色 H：三条矩形路径，完全不依赖字体（目标机可能没装对应无衬线字体）。
void paintH(QPainter* painter, const QRectF& rect) {
    const QPointF center = toPoint(rect, kRingCenterX, kRingCenterY);
    const double w = rect.width() * kHWidth;
    const double h = rect.width() * kHHeight;
    const double stroke = rect.width() * kHStroke;
    const double left = center.x() - w * 0.5;
    const double top = center.y() - h * 0.5;

    QPainterPath path;
    path.addRoundedRect(QRectF(left, top, stroke, h), stroke * 0.22, stroke * 0.22);
    path.addRoundedRect(QRectF(left + w - stroke, top, stroke, h), stroke * 0.22,
                        stroke * 0.22);
    path.addRect(QRectF(left, top + (h - stroke) * 0.5, w, stroke));

    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(0xFB, 0xFB, 0xFD));
    painter->drawPath(path);
}

// 银色斜线：从环内右下甩到右下方，模拟设计稿的 Q 尾。
void paintTail(QPainter* painter, const QRectF& rect) {
    QPainterPath path;
    path.moveTo(toPoint(rect, 0.575, 0.648));
    path.cubicTo(toPoint(rect, 0.632, 0.700), toPoint(rect, 0.668, 0.742),
                 toPoint(rect, 0.706, 0.752));
    path.cubicTo(toPoint(rect, 0.738, 0.760), toPoint(rect, 0.762, 0.766),
                 toPoint(rect, 0.797, 0.782));

    const double width = rect.width() * kTailWidth;

    // 先用深色描一遍，制造侧边立体感（设计稿下缘 #4A525C）。
    QPen underPen(QColor(0x4A, 0x52, 0x5C, 210), width);
    underPen.setCapStyle(Qt::RoundCap);
    painter->setPen(underPen);
    painter->setBrush(Qt::NoBrush);
    painter->translate(0.0, width * 0.18);
    painter->drawPath(path);
    painter->translate(0.0, -width * 0.18);

    QLinearGradient gradient(toPoint(rect, 0.58, 0.62), toPoint(rect, 0.80, 0.80));
    gradient.setColorAt(0.0, QColor(0xE6, 0xE9, 0xED));
    gradient.setColorAt(0.6, QColor(0xC2, 0xC8, 0xD0));
    gradient.setColorAt(1.0, QColor(0x8E, 0x96, 0xA0));

    QPen pen(QBrush(gradient), width);
    pen.setCapStyle(Qt::RoundCap);
    painter->setPen(pen);
    painter->drawPath(path);
}

}  // namespace

void paintLogo(QPainter& painter, const QRectF& rect, bool withTile) {
    if (rect.isEmpty()) {
        return;
    }
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    // 以短边为准做成正方形，避免非等比矩形把 Logo 拉变形。
    const double side = std::min(rect.width(), rect.height());
    const QRectF box(rect.center().x() - side * 0.5, rect.center().y() - side * 0.5,
                     side, side);

    if (withTile) {
        // 底：圆角方形 + 45° 三段渐变（右上亮、左下暗）。
        QLinearGradient base(toPoint(box, 0.86, 0.10), toPoint(box, 0.10, 0.92));
        base.setColorAt(0.00, QColor(0x4F, 0x5A, 0x6C));
        base.setColorAt(0.52, QColor(0x1B, 0x25, 0x34));
        base.setColorAt(1.00, QColor(0x08, 0x12, 0x1A));
        painter.setPen(Qt::NoPen);
        painter.setBrush(base);
        const double radius = box.width() * kTileRadius;
        painter.drawRoundedRect(box, radius, radius);
    }

    paintRing(&painter, box);
    paintH(&painter, box);
    paintTail(&painter, box);

    painter.restore();
}

QPixmap renderLogo(int px, bool withTile) {
    const int size = px > 0 ? px : 64;
    QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    {
        QPainter painter(&image);
        paintLogo(painter, QRectF(0.0, 0.0, size, size), withTile);
    }
    return QPixmap::fromImage(image);
}

}  // namespace xc::brand
