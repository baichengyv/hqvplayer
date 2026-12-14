#pragma once

#include <QMainWindow>
#include <QPoint>
#include <QPointer>
#include <QRect>
#include <QString>

class QEvent;
class QPaintEvent;
class QWidget;

namespace xc::ui {

// 无边框窗口骨架（0.6.0）。
//
// 设计要点（架构文档 §3.2/§3.3）：
//   * 圆角主用 setMask(QRegion)（X Shape Bounding）——无合成器也生效，且能裁掉子控件方角；
//   * WA_TranslucentBackground 只作可选增强（XC_UI_TRANSLUCENT=1 且平台给了 ARGB visual）；
//   * 拖动/8 向缩放/光标全部挂在 qApp 级 eventFilter 上：ukui 会给每个控件独立的原生
//     X 窗口，只有应用级过滤器能保证在事件投给任何子控件之前先看到它；
//   * Qt 5.9.5 没有 QWindow::startSystemMove()，拖动自己算差值 move()。
class FramelessWindow : public QMainWindow {
    Q_OBJECT
public:
    enum class Edge {
        None,
        Left,
        Right,
        Top,
        Bottom,
        TopLeft,
        TopRight,
        BottomLeft,
        BottomRight
    };

    explicit FramelessWindow(QWidget* parent = nullptr);
    ~FramelessWindow() override;

    // 0 = 直角（最大化/全屏用）。
    void setCornerRadius(int px);
    int cornerRadius() const { return radius_; }
    void setResizeBand(int px);
    // 记录可拖动区（标题栏）：拖动由 TitleBar 的 press 触发，移动由本类统一处理。
    void setTitleBar(QWidget* bar);
    bool isMiniMode() const { return miniMode_; }
    // 画中画：缩小 + 置顶 + 隐藏标题栏/侧栏/控制条（由 MainWindow 响应信号完成）。
    void setMiniMode(bool on);
    bool isFakeMaximized() const { return fakeMaximized_; }

public slots:
    void toggleMaximize();
    void beginTitleDrag(const QPoint& globalPos);

signals:
    void maximizeChanged(bool maximized);
    void miniModeChanged(bool on);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    Edge edgeAt(const QPoint& local) const;
    // 圆角矩形 → QPolygon → QRegion → setMask（最大化/全屏时清空 mask）。
    void applyShape();
    void beginResize(Edge edge, const QPoint& globalPos);
    void onResizeMove(const QPoint& globalPos);
    void endResize();
    void updateEdgeCursor(QWidget* watched, const QPoint& globalPos);
    void resetCursor();
    // 按下点是否落在"不允许拖动/缩放"的控件上（按钮/滑块/列表/显式标记）。
    bool isNoDragWidget(QObject* watched) const;
    bool widgetBelongsToThisWindow(QObject* watched) const;

    QWidget* titleBar_ = nullptr;
    int radius_ = 16;
    int band_ = 6;
    bool translucent_ = false;
    bool shapeApplied_ = false;
    bool fakeMaximized_ = false;
    bool miniMode_ = false;
    bool suppressClick_ = false;

    Edge resizing_ = Edge::None;
    QRect normalGeom_;
    QRect resizeStartRect_;
    QPoint dragOffset_;
    QPoint dragPressGlobal_;
    QPoint resizeStartGlobal_;
    bool dragPending_ = false;
    bool dragging_ = false;

    QPointer<QWidget> cursorOwner_;
    QRect miniSavedGeometry_;
    int miniSavedRadius_ = 16;
    int miniSavedBand_ = 6;
};

}  // namespace xc::ui
