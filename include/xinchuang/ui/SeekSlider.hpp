#pragma once

#include <QWidget>

class QPaintEvent;

// 自绘进度条：不用 QSlider（Qt 5.9 的 QSlider::handle 尺寸/负边距在不同风格下
// 表现不一致，无法稳定还原设计稿的 6px 轨道 + 12px 白色圆点）。
//
// 交互：按下即定位（立即 seek），拖拽期间只更新本地值不回写（避免 seek 抖动），
// 松手时再发一次最终位置。
namespace xc::ui {

class SeekSlider : public QWidget {
    Q_OBJECT
public:
    explicit SeekSlider(QWidget* parent = nullptr);

    void setDuration(double seconds);
    void setPosition(double seconds);
    double duration() const { return duration_; }
    double position() const { return position_; }
    bool isDragging() const { return dragging_; }

    QSize sizeHint() const override;

signals:
    void seekRequested(double seconds);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void enterEvent(QEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    // 轨道在控件内的水平范围（两端留出滑块半径，保证 0%/100% 处圆点完整）。
    int trackLeft() const;
    int trackRight() const;
    int positionToX(double seconds) const;
    double xToPosition(int x) const;
    void updateFromX(int x, bool emitSeek);

    double duration_ = 0.0;
    double position_ = 0.0;
    bool dragging_ = false;
    bool hovered_ = false;
};

}  // namespace xc::ui
