#include "xinchuang/ui/FramelessWindow.hpp"

#include <QAbstractButton>
#include <QAbstractSlider>
#include <QApplication>
#include <QCoreApplication>
#include <QCursor>
#include <QEvent>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPolygon>
#include <QRegion>
#include <QResizeEvent>
#include <QScreen>
#include <QShowEvent>
#include <QTimer>
#include <QVariant>
#include <QWidget>
#include <QWindow>

#include <algorithm>
#include <cstdlib>

#include "xinchuang/ui/Theme.hpp"

namespace xc::ui {
namespace {

// 拖动阈值：低于它不移动窗口，避免双击时先挪 1px 导致双击判定失效。
constexpr int kDragThresholdPx = 3;
// 最小窗口尺寸（B3 验收）。
constexpr int kMinWindowWidth = 640;
constexpr int kMinWindowHeight = 400;
// 画中画迷你窗尺寸（B13 验收）。
constexpr int kMiniWidth = 360;
constexpr int kMiniHeight = 202;
constexpr int kMiniRadius = 10;

bool propertyNoDrag(const QWidget* widget) {
    return widget != nullptr && widget->property("xcNoDrag").toBool();
}

}  // namespace

FramelessWindow::FramelessWindow(QWidget* parent) : QMainWindow(parent) {
    setObjectName(QStringLiteral("mainWindow"));
    setWindowFlags(windowFlags() | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_StyledBackground, true);
    setMinimumSize(kMinWindowWidth, kMinWindowHeight);

    radius_ = Theme::tokens().windowRadius;
    band_ = Theme::tokens().resizeBand;
    // XC_UI_RESIZE_BAND 可覆盖命中带宽；0 表示关闭缩放（调试/极端环境用）。
    const char* bandEnv = std::getenv("XC_UI_RESIZE_BAND");
    if (bandEnv != nullptr && bandEnv[0] != '\0') {
        const int value = QString::fromLocal8Bit(bandEnv).toInt();
        band_ = value >= 0 ? value : band_;
    }
    // Plan B（透明 + 抗锯齿圆角）默认关闭：kare 容器里拿不到 ARGB visual 时会出现黑角。
    const char* translucentEnv = std::getenv("XC_UI_TRANSLUCENT");
    if (translucentEnv != nullptr && QByteArray(translucentEnv) == "1") {
        setAttribute(Qt::WA_TranslucentBackground, true);
        translucent_ = true;
    }

    if (qApp != nullptr) {
        qApp->installEventFilter(this);
    }
}

FramelessWindow::~FramelessWindow() {
    if (qApp != nullptr) {
        qApp->removeEventFilter(this);
    }
}

void FramelessWindow::setCornerRadius(int px) {
    const int radius = px > 0 ? px : 0;
    if (radius_ == radius) {
        return;
    }
    radius_ = radius;
    applyShape();
    update();
}

void FramelessWindow::setResizeBand(int px) {
    band_ = px > 0 ? px : 0;
}

void FramelessWindow::setTitleBar(QWidget* bar) {
    titleBar_ = bar;
    if (titleBar_ != nullptr) {
        // 标题栏自身拖动由它发信号，事件过滤器里不需要再识别控件类型。
        titleBar_->setProperty("xcTitleBar", true);
    }
}

void FramelessWindow::applyShape() {
    if (radius_ <= 0 || isMaximized() || isFullScreen() || fakeMaximized_) {
        if (!mask().isEmpty()) {
            clearMask();
        }
        return;
    }
    QPainterPath path;
    path.addRoundedRect(QRectF(0.0, 0.0, width(), height()), radius_, radius_);
    const QRegion region(path.toFillPolygon().toPolygon());
    setMask(region);
}

void FramelessWindow::paintEvent(QPaintEvent* event) {
    QMainWindow::paintEvent(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    // QSS 在顶层窗口上画的边框会被 centralWidget 盖住，因此自己画 1px 内描边。
    QPen pen(Theme::tokens().border);
    pen.setWidth(1);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    const QRectF outline = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    if (radius_ > 0) {
        painter.drawRoundedRect(outline, radius_, radius_);
    } else {
        painter.drawRect(outline);
    }
}

void FramelessWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    if (!shapeApplied_) {
        // Plan B 复核：show 之后才拿得到 QWindow，确认平台是否真的给了 ARGB visual。
        if (translucent_) {
            QWindow* handle = windowHandle();
            const bool hasAlpha =
                handle != nullptr && handle->format().alphaBufferSize() > 0;
            if (!hasAlpha) {
                setAttribute(Qt::WA_TranslucentBackground, false);
                translucent_ = false;
            }
        }
        applyShape();
        shapeApplied_ = true;
    }
}

void FramelessWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    applyShape();
}

void FramelessWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    if (event != nullptr && event->type() == QEvent::WindowStateChange) {
        if (isMaximized() && !miniMode_) {
            radius_ = 0;
            applyShape();
            emit maximizeChanged(true);
        } else if (!isMaximized() && !miniMode_ && !isFullScreen()) {
            radius_ = Theme::tokens().windowRadius;
            applyShape();
            emit maximizeChanged(false);
        }
    }
}

void FramelessWindow::toggleMaximize() {
    if (isFullScreen() || miniMode_) {
        return;
    }
    if (isMaximized() || fakeMaximized_) {
        if (fakeMaximized_) {
            fakeMaximized_ = false;
            setGeometry(normalGeom_);
        } else {
            showNormal();
        }
        radius_ = Theme::tokens().windowRadius;
        applyShape();
        emit maximizeChanged(false);
        return;
    }

    normalGeom_ = geometry();
    showMaximized();
    // 某些 WM 在 frameless 下拒绝 _NET_WM_STATE_MAXIMIZED：一次性检查后回退到
    // 「铺满可用屏幕」的假最大化，并记住还原几何。
    QTimer::singleShot(0, this, [this]() {
        if (!isMaximized() && !isFullScreen()) {
            fakeMaximized_ = true;
            QScreen* screen = QGuiApplication::primaryScreen();
            if (screen != nullptr) {
                setGeometry(screen->availableGeometry());
            }
        }
        radius_ = 0;
        applyShape();
        emit maximizeChanged(isMaximized() || fakeMaximized_);
    });
}

void FramelessWindow::beginTitleDrag(const QPoint& globalPos) {
    if (isMaximized() || fakeMaximized_) {
        return;
    }
    dragPending_ = true;
    dragging_ = false;
    dragPressGlobal_ = globalPos;
    dragOffset_ = globalPos - frameGeometry().topLeft();
}

void FramelessWindow::setMiniMode(bool on) {
    if (miniMode_ == on) {
        return;
    }
    miniMode_ = on;
    if (on) {
        miniSavedGeometry_ = geometry();
        miniSavedRadius_ = radius_;
        miniSavedBand_ = band_;
        setWindowFlags(windowFlags() | Qt::WindowStaysOnTopHint);
        radius_ = kMiniRadius;
        band_ = 0;
        // 顺序关键：先让派生类收起标题栏/侧栏/控制条并放开布局最小尺寸约束，
        // 再设置最小尺寸并缩到 360×202。反过来做时 Qt 会把 resize 夹到布局
        // 计算出的最小尺寸上，迷你窗根本缩不进去（0.6.0 自测发现的真实缺陷）。
        emit miniModeChanged(true);
        setMinimumSize(kMiniWidth, kMiniHeight);
        resize(kMiniWidth, kMiniHeight);
        show();
        raise();
        activateWindow();
        // 迷你窗保持在原位置：setWindowFlags 会重建原生窗口，部分 WM 会把
        // 新窗口摆到屏幕左上角，这里显式回到进入前的位置。
        if (!miniSavedGeometry_.isEmpty()) {
            move(miniSavedGeometry_.topLeft());
        }
        applyShape();
    } else {
        setWindowFlags(windowFlags() & ~Qt::WindowStaysOnTopHint);
        radius_ = miniSavedRadius_ > 0 ? miniSavedRadius_ : Theme::tokens().windowRadius;
        band_ = miniSavedBand_;
        // 退出顺序与进入相反：先放开尺寸再恢复组件可见性，避免恢复过程中被
        // 360×202 的最小尺寸二次夹住。
        setMinimumSize(kMinWindowWidth, kMinWindowHeight);
        emit miniModeChanged(false);
        if (!miniSavedGeometry_.isEmpty()) {
            setGeometry(miniSavedGeometry_);
        } else {
            resize(1180, 680);
        }
        show();
        raise();
        applyShape();
    }
}

bool FramelessWindow::widgetBelongsToThisWindow(QObject* watched) const {
    auto* widget = qobject_cast<QWidget*>(watched);
    if (widget == nullptr) {
        return false;
    }
    return widget->window() == this;
}

bool FramelessWindow::isNoDragWidget(QObject* watched) const {
    auto* widget = qobject_cast<QWidget*>(watched);
    if (widget == nullptr) {
        return false;
    }
    // 从命中控件沿祖先链上溯到窗口本身：任一环节是按钮/滑块/列表/viewport 都不拖动。
    for (QWidget* current = widget; current != nullptr && current != this;
         current = current->parentWidget()) {
        if (propertyNoDrag(current)) {
            return true;
        }
        if (qobject_cast<QAbstractButton*>(current) != nullptr) {
            return true;
        }
        if (qobject_cast<QAbstractSlider*>(current) != nullptr) {
            return true;
        }
        // 菜单/弹出层：不属于拖动语义。
        if (current->window() != this) {
            return true;
        }
    }
    return false;
}

FramelessWindow::Edge FramelessWindow::edgeAt(const QPoint& local) const {
    if (band_ <= 0) {
        return Edge::None;
    }
    const int w = width();
    const int h = height();
    if (local.x() < -1 || local.y() < -1 || local.x() > w || local.y() > h) {
        return Edge::None;
    }
    const int band = band_;
    // 角的命中区不能只用 band*2：窗口圆角（radius_）会按 mask 裁掉四角，
    // band*2=12 的正方形几乎整块落在圆角外侧，鼠标根本进不到窗口里，
    // 4 个角实际拉不动（0.6.0 遗留缺陷，0.6.1 自测发现）。这里把角命中区
    // 扩到 band*2 + radius_：圆角弧线内侧那一圈仍然在 mask 内，可稳定命中。
    const int corner = band * 2 + (radius_ > 0 ? radius_ : 0);  // 角 28×28 优先
    const bool nearLeftX = local.x() < corner;
    const bool nearRightX = local.x() >= w - corner;
    const bool nearTopY = local.y() < corner;
    const bool nearBottomY = local.y() >= h - corner;
    if (nearLeftX && nearTopY) {
        return Edge::TopLeft;
    }
    if (nearRightX && nearTopY) {
        return Edge::TopRight;
    }
    if (nearLeftX && nearBottomY) {
        return Edge::BottomLeft;
    }
    if (nearRightX && nearBottomY) {
        return Edge::BottomRight;
    }
    if (local.x() < band) {
        return Edge::Left;
    }
    if (local.x() >= w - band) {
        return Edge::Right;
    }
    if (local.y() < band) {
        return Edge::Top;
    }
    if (local.y() >= h - band) {
        return Edge::Bottom;
    }
    return Edge::None;
}

void FramelessWindow::beginResize(Edge edge, const QPoint& globalPos) {
    resizing_ = edge;
    resizeStartRect_ = geometry();
    resizeStartGlobal_ = globalPos;
}

void FramelessWindow::onResizeMove(const QPoint& globalPos) {
    if (resizing_ == Edge::None) {
        return;
    }
    const int dx = globalPos.x() - resizeStartGlobal_.x();
    const int dy = globalPos.y() - resizeStartGlobal_.y();
    QRect target = resizeStartRect_;

    const bool moveLeft =
        resizing_ == Edge::Left || resizing_ == Edge::TopLeft ||
        resizing_ == Edge::BottomLeft;
    const bool moveRight =
        resizing_ == Edge::Right || resizing_ == Edge::TopRight ||
        resizing_ == Edge::BottomRight;
    const bool moveTop = resizing_ == Edge::Top || resizing_ == Edge::TopLeft ||
                         resizing_ == Edge::TopRight;
    const bool moveBottom =
        resizing_ == Edge::Bottom || resizing_ == Edge::BottomLeft ||
        resizing_ == Edge::BottomRight;

    if (moveLeft) {
        target.setLeft(resizeStartRect_.left() + dx);
    }
    if (moveRight) {
        target.setRight(resizeStartRect_.right() + dx);
    }
    if (moveTop) {
        target.setTop(resizeStartRect_.top() + dy);
    }
    if (moveBottom) {
        target.setBottom(resizeStartRect_.bottom() + dy);
    }

    // 最小尺寸钳制：从左侧/上侧拉时保持右/下边界不动。
    if (target.width() < kMinWindowWidth) {
        if (moveLeft) {
            target.setLeft(target.right() - kMinWindowWidth + 1);
        }
        target.setWidth(kMinWindowWidth);
    }
    if (target.height() < kMinWindowHeight) {
        if (moveTop) {
            target.setTop(target.bottom() - kMinWindowHeight + 1);
        }
        target.setHeight(kMinWindowHeight);
    }

    setGeometry(target);
    applyShape();
}

void FramelessWindow::endResize() {
    resizing_ = Edge::None;
    applyShape();
    resetCursor();
    update();
}

void FramelessWindow::resetCursor() {
    if (!cursorOwner_.isNull()) {
        cursorOwner_->unsetCursor();
        cursorOwner_.clear();
    }
}

void FramelessWindow::updateEdgeCursor(QWidget* watched, const QPoint& globalPos) {
    if (watched == nullptr || isMaximized() || fakeMaximized_ || isFullScreen() ||
        miniMode_ || band_ <= 0) {
        resetCursor();
        return;
    }
    const Edge edge = edgeAt(mapFromGlobal(globalPos));
    if (edge == Edge::None) {
        resetCursor();
        return;
    }
    Qt::CursorShape shape = Qt::ArrowCursor;
    switch (edge) {
        case Edge::Left:
        case Edge::Right:
            shape = Qt::SizeHorCursor;
            break;
        case Edge::Top:
        case Edge::Bottom:
            shape = Qt::SizeVerCursor;
            break;
        case Edge::TopLeft:
        case Edge::BottomRight:
            shape = Qt::SizeFDiagCursor;
            break;
        case Edge::TopRight:
        case Edge::BottomLeft:
            shape = Qt::SizeBDiagCursor;
            break;
        case Edge::None:
            shape = Qt::ArrowCursor;
            break;
    }
    if (cursorOwner_.data() != watched) {
        resetCursor();
        cursorOwner_ = watched;
    }
    watched->setCursor(shape);
}

bool FramelessWindow::eventFilter(QObject* watched, QEvent* event) {
    if (event == nullptr || !widgetBelongsToThisWindow(watched)) {
        return QMainWindow::eventFilter(watched, event);
    }
    auto* widget = qobject_cast<QWidget*>(watched);
    const QEvent::Type type = event->type();

    if (type == QEvent::MouseButtonPress) {
        auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() == Qt::LeftButton) {
            const QPoint globalPos = mouse->globalPos();
            const Edge edge = edgeAt(mapFromGlobal(globalPos));
            if (edge != Edge::None && !isNoDragWidget(watched)) {
                beginResize(edge, globalPos);
                return true;  // 吞掉：子控件收不到这次按下
            }
        }
        return QMainWindow::eventFilter(watched, event);
    }

    if (type == QEvent::MouseMove) {
        auto* mouse = static_cast<QMouseEvent*>(event);
        const QPoint globalPos = mouse->globalPos();
        if (resizing_ != Edge::None) {
            onResizeMove(globalPos);
            return true;
        }
        if (dragPending_ || dragging_) {
            if (!dragging_) {
                const QPoint delta = globalPos - dragPressGlobal_;
                if (delta.manhattanLength() < kDragThresholdPx) {
                    return false;  // 还在阈值内：不移动，也不吞事件
                }
                dragging_ = true;
                suppressClick_ = true;
            }
            if (dragging_) {
                move(globalPos - dragOffset_);
                return true;
            }
        }
        updateEdgeCursor(widget, globalPos);
        return QMainWindow::eventFilter(watched, event);
    }

    if (type == QEvent::MouseButtonRelease) {
        auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() == Qt::LeftButton) {
            if (resizing_ != Edge::None) {
                endResize();
                return true;
            }
            if (dragPending_ || dragging_) {
                const bool wasDragging = dragging_;
                dragPending_ = false;
                dragging_ = false;
                if (wasDragging) {
                    return true;
                }
            }
        }
        return QMainWindow::eventFilter(watched, event);
    }

    if (type == QEvent::Leave) {
        if (resizing_ == Edge::None) {
            resetCursor();
        }
        return QMainWindow::eventFilter(watched, event);
    }

    if (type == QEvent::Resize && watched == this) {
        applyShape();
    }
    return QMainWindow::eventFilter(watched, event);
}

}  // namespace xc::ui
