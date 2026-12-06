#pragma once

#include <QStatusBar>

#include <QString>

class QLabel;

namespace xc::ui {

// 非阻塞状态提示栏：只更新文本，绝不弹窗或显示模态进度框。
class StatusBar : public QStatusBar {
public:
    explicit StatusBar(QWidget* parent = nullptr);

    void showStatus(const QString& text);

private:
    QLabel* label_{nullptr};
};

}  // namespace xc::ui
