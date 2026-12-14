#include "xinchuang/ui/SeekSlider.hpp"

#include <QEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QRectF>
#include <QSize>

#include <algorithm>
#include <cmath>

#include "xinchuang/ui/Theme.hpp"

namespace xc::ui {
namespace {

constexpr int kTrackHeight = 6;   // 设计稿 8@1920 → 6@1180
constexpr int kHandleSize = 12;   // 滑块直径
constexpr int kHandleHoverSize = 14;
constexpr int kWidgetHeight = 28;  // 控制栏上行行高

}  // namespace

SeekSlider::SeekSlider(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("seekSlider"));
    setProperty("xcNoDrag", true);
    setMouseTracking(true);
    setMinimumHeight(kWidgetHeight);
    setMaximumHeight(kWidgetHeight);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setCursor(Qt::PointingHandCursor);
}

QSize SeekSlider::sizeHint() const {
    return QSize(400, kWidgetHeight);
}

int SeekSlider::trackLeft() const { return kHandleSize / 2; }

int SeekSlider::trackRight() const { return std::max(trackLeft() + 1, width() - kHandleSize / 2); }

int SeekSlider::positionToX(double seconds) const {
    if (duration_ <= 0.0) {
        return trackLeft();
    }
    const double ratio = std::max(0.0, std::min(1.0, seconds / duration_));
    return trackLeft() +
           static_cast<int>(std::lround(ratio * (trackRight() - trackLeft())));
}

double SeekSlider::xToPosition(int x) const {
    if (duration_ <= 0.0) {
        return 0.0;
    }
    const int span = trackRight() - trackLeft();
    if (span <= 0) {
        return 0.0;
    }
    double ratio = static_cast<double>(x - trackLeft()) / static_cast<double>(span);
    ratio = std::max(0.0, std::min(1.0, ratio));
    return ratio * duration_;
}

void SeekSlider::setDuration(double seconds) {
    duration_ = seconds > 0.0 ? seconds : 0.0;
    if (position_ > duration_) {
        position_ = duration_;
    }
    update();
}

void SeekSlider::setPosition(double seconds) {
    // 拖拽中不回写：否则用户的手指会被内核上报的位置"顶回去"。
    if (dragging_) {
        return;
    }
    const double clamped = std::max(0.0, seconds);
    if (std::fabs(clamped - position_) < 0.001) {
        return;
    }
    position_ = clamped;
    update();
}

void SeekSlider::updateFromX(int x, bool emitSeek) {
    const double target = xToPosition(x);
    position_ = target;
    update();
    if (emitSeek) {
        emit seekRequested(target);
    }
}

void SeekSlider::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event);
    const ThemeTokens& tokens = Theme::tokens();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const int centerY = height() / 2;
    const int left = trackLeft();
    const int right = trackRight();
    const int x = positionToX(position_);
    const int trackTop = centerY - kTrackHeight / 2;

    // 未播段
    painter.setPen(Qt::NoPen);
    painter.setBrush(tokens.trackIdle);
    painter.drawRoundedRect(QRectF(left, trackTop, right - left, kTrackHeight),
                            kTrackHeight / 2.0, kTrackHeight / 2.0);

    // 已播段
    if (x > left) {
        painter.setBrush(tokens.trackPlayed);
        painter.drawRoundedRect(QRectF(left, trackTop, x - left, kTrackHeight),
                                kTrackHeight / 2.0, kTrackHeight / 2.0);
    }

    // 滑块
    const int handle = (hovered_ || dragging_) ? kHandleHoverSize : kHandleSize;
    painter.setBrush(tokens.handle);
    painter.drawEllipse(QPointF(x, centerY), handle / 2.0, handle / 2.0);
}

void SeekSlider::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    dragging_ = true;
    updateFromX(event->pos().x(), true);
    event->accept();
}

void SeekSlider::mouseMoveEvent(QMouseEvent* event) {
    if (dragging_) {
        // 只更新本地位置；seek 在松手时统一发一次，避免解码子进程被反复重启。
        updateFromX(event->pos().x(), false);
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void SeekSlider::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && dragging_) {
        dragging_ = false;
        updateFromX(event->pos().x(), true);
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void SeekSlider::enterEvent(QEvent* event) {
    hovered_ = true;
    update();
    QWidget::enterEvent(event);
}

void SeekSlider::leaveEvent(QEvent* event) {
    hovered_ = false;
    update();
    QWidget::leaveEvent(event);
}

}  // namespace xc::ui
