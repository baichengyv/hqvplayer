#include "xinchuang/ui/IconFactory.hpp"

#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPolygonF>
#include <QPointF>
#include <QString>

#include <cmath>

namespace xc::ui {
namespace {

// 设计网格边长：所有 path 坐标都在 0..24 内描述，绘制时整体缩放。
constexpr double kGrid = 24.0;

struct GlyphArt {
    QPainterPath stroke;  // 描边部分（圆头端点）
    QPainterPath fill;    // 实心部分
    double strokeWidth = 2.0;
};

QPainterPath polygonPath(std::initializer_list<QPointF> points) {
    QPainterPath path;
    bool first = true;
    for (const QPointF& point : points) {
        if (first) {
            path.moveTo(point);
            first = false;
        } else {
            path.lineTo(point);
        }
    }
    path.closeSubpath();
    return path;
}

QPainterPath polylinePath(std::initializer_list<QPointF> points) {
    QPainterPath path;
    bool first = true;
    for (const QPointF& point : points) {
        if (first) {
            path.moveTo(point);
            first = false;
        } else {
            path.lineTo(point);
        }
    }
    return path;
}

// 喇叭：x 3..10，y 5..19（与设计稿「x 3..10,y 9..15 主体」一致）。
QPainterPath speakerPath() {
    return polygonPath({QPointF(3, 9), QPointF(6, 9), QPointF(11, 4.5),
                        QPointF(11, 19.5), QPointF(6, 15), QPointF(3, 15)});
}

QPainterPath volumeArcPath(double radius) {
    QPainterPath path;
    const QRectF rect(11.0 - radius, 12.0 - radius, radius * 2.0, radius * 2.0);
    path.arcMoveTo(rect, 55.0);
    path.arcTo(rect, 55.0, -110.0);
    return path;
}

GlyphArt artFor(Glyph glyph) {
    GlyphArt art;
    switch (glyph) {
        case Glyph::PrevFrame:
            // 竖线 x=5（宽 2）+ 三角 (19,6)-(9,12)-(19,18)
            art.fill.addRect(QRectF(4.0, 6.0, 2.0, 12.0));
            art.fill.addPath(polygonPath({QPointF(19, 6), QPointF(10, 12), QPointF(19, 18)}));
            break;
        case Glyph::NextFrame:
            art.fill.addRect(QRectF(18.0, 6.0, 2.0, 12.0));
            art.fill.addPath(polygonPath({QPointF(5, 6), QPointF(14, 12), QPointF(5, 18)}));
            break;
        case Glyph::Play:
            art.fill.addPath(polygonPath({QPointF(8, 5), QPointF(8, 19), QPointF(19, 12)}));
            break;
        case Glyph::Pause:
            art.fill.addRoundedRect(QRectF(7.5, 5.0, 3.2, 14.0), 1.2, 1.2);
            art.fill.addRoundedRect(QRectF(13.3, 5.0, 3.2, 14.0), 1.2, 1.2);
            break;
        case Glyph::Stop:
            // 停止：实心圆角方块（与 Play 的实心三角同权重）。
            // 24 网格内边长 12.5、居中（5.75..18.25）、圆角 2，略小于 Play 三角的高度，
            // 视觉重量与相邻的上一帧/下一帧（实心三角 + 竖条）持平。
            art.fill.addRoundedRect(QRectF(5.75, 5.75, 12.5, 12.5), 2.0, 2.0);
            break;
        case Glyph::PrevItem:
            art.fill.addPath(polygonPath({QPointF(12, 6), QPointF(4, 12), QPointF(12, 18)}));
            art.fill.addPath(polygonPath({QPointF(21, 6), QPointF(13, 12), QPointF(21, 18)}));
            break;
        case Glyph::NextItem:
            art.fill.addPath(polygonPath({QPointF(12, 6), QPointF(20, 12), QPointF(12, 18)}));
            art.fill.addPath(polygonPath({QPointF(3, 6), QPointF(11, 12), QPointF(3, 18)}));
            break;
        case Glyph::VolumeHigh:
            art.fill.addPath(speakerPath());
            art.stroke.addPath(volumeArcPath(5.0));
            art.stroke.addPath(volumeArcPath(8.6));
            art.strokeWidth = 1.8;
            break;
        case Glyph::VolumeLow:
            art.fill.addPath(speakerPath());
            art.stroke.addPath(volumeArcPath(5.0));
            art.strokeWidth = 1.8;
            break;
        case Glyph::VolumeMute:
            art.fill.addPath(speakerPath());
            art.stroke.addPath(polylinePath({QPointF(14.5, 9), QPointF(20, 15)}));
            art.stroke.addPath(polylinePath({QPointF(20, 9), QPointF(14.5, 15)}));
            art.strokeWidth = 1.8;
            break;
        case Glyph::FullscreenEnter:
            art.stroke.addPath(polylinePath({QPointF(4, 9), QPointF(4, 4), QPointF(9, 4)}));
            art.stroke.addPath(polylinePath({QPointF(15, 4), QPointF(20, 4), QPointF(20, 9)}));
            art.stroke.addPath(polylinePath({QPointF(20, 15), QPointF(20, 20), QPointF(15, 20)}));
            art.stroke.addPath(polylinePath({QPointF(9, 20), QPointF(4, 20), QPointF(4, 15)}));
            art.strokeWidth = 1.9;
            break;
        case Glyph::FullscreenExit:
            art.stroke.addPath(polylinePath({QPointF(9, 4), QPointF(9, 9), QPointF(4, 9)}));
            art.stroke.addPath(polylinePath({QPointF(15, 4), QPointF(15, 9), QPointF(20, 9)}));
            art.stroke.addPath(polylinePath({QPointF(20, 15), QPointF(15, 15), QPointF(15, 20)}));
            art.stroke.addPath(polylinePath({QPointF(4, 15), QPointF(9, 15), QPointF(9, 20)}));
            art.strokeWidth = 1.9;
            break;
        case Glyph::Playlist:
            // 三条横线 + 左侧三个圆点
            art.stroke.addPath(polylinePath({QPointF(9, 7), QPointF(20, 7)}));
            art.stroke.addPath(polylinePath({QPointF(9, 12), QPointF(20, 12)}));
            art.stroke.addPath(polylinePath({QPointF(9, 17), QPointF(20, 17)}));
            art.strokeWidth = 1.9;
            art.fill.addEllipse(QPointF(5.0, 7.0), 1.3, 1.3);
            art.fill.addEllipse(QPointF(5.0, 12.0), 1.3, 1.3);
            art.fill.addEllipse(QPointF(5.0, 17.0), 1.3, 1.3);
            break;
        case Glyph::Pip:
            // 外框 18×14 圆角 2 + 内框 8×6 右下
            art.stroke.addRoundedRect(QRectF(3.0, 5.0, 18.0, 14.0), 2.0, 2.0);
            art.strokeWidth = 1.7;
            art.fill.addRoundedRect(QRectF(12.0, 12.5, 8.0, 5.5), 1.2, 1.2);
            break;
        case Glyph::More:
            art.fill.addEllipse(QPointF(6.0, 12.0), 1.7, 1.7);
            art.fill.addEllipse(QPointF(12.0, 12.0), 1.7, 1.7);
            art.fill.addEllipse(QPointF(18.0, 12.0), 1.7, 1.7);
            break;
        case Glyph::Folder:
            art.stroke.moveTo(3.0, 8.0);
            art.stroke.lineTo(9.0, 8.0);
            art.stroke.lineTo(11.0, 10.0);
            art.stroke.lineTo(21.0, 10.0);
            art.stroke.lineTo(21.0, 18.5);
            art.stroke.lineTo(3.0, 18.5);
            art.stroke.closeSubpath();
            art.strokeWidth = 1.8;
            break;
        case Glyph::AddFile:
            art.fill.addRoundedRect(QRectF(10.8, 5.0, 2.4, 14.0), 1.0, 1.0);
            art.fill.addRoundedRect(QRectF(5.0, 10.8, 14.0, 2.4), 1.0, 1.0);
            break;
        case Glyph::FileEntry:
            art.stroke.moveTo(6.0, 3.0);
            art.stroke.lineTo(14.0, 3.0);
            art.stroke.lineTo(19.0, 8.0);
            art.stroke.lineTo(19.0, 21.0);
            art.stroke.lineTo(6.0, 21.0);
            art.stroke.closeSubpath();
            art.stroke.moveTo(14.0, 3.0);
            art.stroke.lineTo(14.0, 8.0);
            art.stroke.lineTo(19.0, 8.0);
            art.stroke.moveTo(9.0, 13.0);
            art.stroke.lineTo(16.0, 13.0);
            art.stroke.moveTo(9.0, 17.0);
            art.stroke.lineTo(16.0, 17.0);
            art.strokeWidth = 1.6;
            break;
        case Glyph::ChevronDown:
            art.stroke.addPath(
                polylinePath({QPointF(8, 10), QPointF(12, 14), QPointF(16, 10)}));
            art.strokeWidth = 1.9;
            break;
        case Glyph::WinMinimize:
            art.stroke.addPath(polylinePath({QPointF(5, 12), QPointF(19, 12)}));
            art.strokeWidth = 1.5;
            break;
        case Glyph::WinMaximize:
            art.stroke.addRect(QRectF(6.5, 6.5, 11.0, 11.0));
            art.strokeWidth = 1.5;
            break;
        case Glyph::WinRestore:
            art.stroke.addRect(QRectF(9.0, 5.5, 9.0, 9.0));
            art.stroke.addRect(QRectF(5.5, 9.0, 9.0, 9.0));
            art.strokeWidth = 1.5;
            break;
        case Glyph::WinClose:
            art.stroke.addPath(polylinePath({QPointF(6.5, 6.5), QPointF(17.5, 17.5)}));
            art.stroke.addPath(polylinePath({QPointF(17.5, 6.5), QPointF(6.5, 17.5)}));
            art.strokeWidth = 1.5;
            break;
        case Glyph::Remove:
            // 「移除」：比窗口关闭键收一点（7..17），线更粗，在 20px 的小按钮里更易辨认。
            art.stroke.addPath(polylinePath({QPointF(7, 7), QPointF(17, 17)}));
            art.stroke.addPath(polylinePath({QPointF(17, 7), QPointF(7, 17)}));
            art.strokeWidth = 2.0;
            break;
    }
    return art;
}

QString cacheKey(Glyph glyph, int px, const QColor& color, qreal dpr) {
    return QStringLiteral("%1:%2:%3:%4:%5")
        .arg(static_cast<int>(glyph))
        .arg(px)
        .arg(color.rgba())
        .arg(QString::number(dpr, 'f', 2))
        .arg(color.alpha());
}

}  // namespace

QPixmap IconFactory::pixmap(Glyph glyph, int px, const QColor& color, qreal dpr) {
    const int logical = px > 0 ? px : 16;
    const qreal ratio = dpr > 0.0 ? dpr : 1.0;
    const int device = static_cast<int>(std::lround(logical * ratio));
    QPixmap pm(device > 0 ? device : logical, device > 0 ? device : logical);
    pm.fill(Qt::transparent);
    pm.setDevicePixelRatio(ratio);

    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.scale(pm.width() / kGrid, pm.height() / kGrid);
    const GlyphArt art = artFor(glyph);
    if (!art.fill.isEmpty()) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawPath(art.fill);
    }
    if (!art.stroke.isEmpty()) {
        QPen pen(color, art.strokeWidth);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(art.stroke);
    }
    painter.end();
    return pm;
}

QIcon IconFactory::icon(Glyph glyph, int px, const QColor& idle, const QColor& hover,
                        const QColor& on) {
    const qreal dpr = 1.0;
    const QString key = QStringLiteral("%1|%2|%3|%4|%5")
                            .arg(static_cast<int>(glyph))
                            .arg(px)
                            .arg(idle.rgba())
                            .arg(hover.rgba())
                            .arg(on.rgba());
    static QHash<QString, QIcon> cache;
    const auto found = cache.constFind(key);
    if (found != cache.constEnd()) {
        return found.value();
    }
    QIcon icon;
    icon.addPixmap(pixmap(glyph, px, idle, dpr), QIcon::Normal, QIcon::Off);
    icon.addPixmap(pixmap(glyph, px, hover, dpr), QIcon::Active, QIcon::Off);
    icon.addPixmap(pixmap(glyph, px, idle, dpr), QIcon::Normal, QIcon::On);
    icon.addPixmap(pixmap(glyph, px, on, dpr), QIcon::Active, QIcon::On);
    icon.addPixmap(pixmap(glyph, px, on, dpr), QIcon::Selected, QIcon::Off);
    cache.insert(key, icon);
    return icon;
}

void IconFactory::paintGlyph(QPainter& painter, Glyph glyph, const QRectF& box,
                             const QColor& color) {
    if (box.isEmpty()) {
        return;
    }
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    const double side = std::min(box.width(), box.height());
    painter.translate(box.center().x() - side * 0.5, box.center().y() - side * 0.5);
    painter.scale(side / kGrid, side / kGrid);

    const GlyphArt art = artFor(glyph);
    if (!art.fill.isEmpty()) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawPath(art.fill);
    }
    if (!art.stroke.isEmpty()) {
        QPen pen(color, art.strokeWidth);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(art.stroke);
    }
    painter.restore();
}

}  // namespace xc::ui
