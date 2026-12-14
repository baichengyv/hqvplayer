// 0.6.0 起废弃：状态提示改为视频区左下角 toast（VideoSurface::showToast）。
// 本类不再被任何装配代码引用，也不参与构建；保留源文件仅为维持黑名单基线
// 的 80 条约束（见 docs/architecture/UI-REDESIGN-0.6.0.md D8 与交付说明）。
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
