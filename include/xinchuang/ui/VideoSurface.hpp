#pragma once

#include <QWidget>

#include <cstdint>

class QPaintEvent;

namespace xc::ui {

// 视频渲染窗口：把原生 winId 透出给播放内核嵌入。
class VideoSurface : public QWidget {
public:
    explicit VideoSurface(QWidget* parent = nullptr);

    std::uintptr_t windowHandleValue() const;

protected:
    void paintEvent(QPaintEvent* event) override;
};

}  // namespace xc::ui
