#pragma once

#include <QString>
#include <QWidget>

class QMouseEvent;
class QPaintEvent;

namespace xc::ui {

// 自绘标题栏：标题 + 最小化/最大化(还原)/关闭 三个 44×44 命中区。
// 拖动只由本控件发信号，实际 move 由 FramelessWindow 统一处理
// （Qt 5.9.5 没有 QWindow::startSystemMove，且 ukui 下事件可能落在子原生窗口）。
class TitleBar : public QWidget {
    Q_OBJECT
public:
    explicit TitleBar(QWidget* parent = nullptr);

    void setTitle(const QString& text);
    QString title() const { return title_; }
    // 切换 WinMaximize / WinRestore 图标。
    void setMaximizedState(bool maximized);

signals:
    void minimizeRequested();
    void maximizeRequested();
    void closeRequested();
    void dragRequested(const QPoint& globalPos);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    // 0=最小化 1=最大化/还原 2=关闭
    QRect buttonRect(int index) const;
    int buttonAt(const QPoint& pos) const;

    QString title_;
    bool maximized_ = false;
    int hoverIndex_ = -1;
    int pressedIndex_ = -1;
};

}  // namespace xc::ui
