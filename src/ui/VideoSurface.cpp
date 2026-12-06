#include "xinchuang/ui/VideoSurface.hpp"

#include <QColor>
#include <QPaintEvent>
#include <QPainter>

namespace xc::ui {

VideoSurface::VideoSurface(QWidget* parent) : QWidget(parent) {
    setAutoFillBackground(false);
    setMinimumSize(640, 360);
}

std::uintptr_t VideoSurface::windowHandleValue() const {
    return static_cast<std::uintptr_t>(winId());
}

void VideoSurface::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event);
    QPainter painter(this);
    painter.fillRect(rect(), QColor(0, 0, 0));
}

}  // namespace xc::ui
