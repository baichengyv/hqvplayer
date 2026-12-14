// 0.6.0 起废弃：状态提示改为视频区左下角 toast（VideoSurface::showToast）。
// 本类不再被任何装配代码引用，也不参与构建；保留源文件仅为维持黑名单基线
// 的 80 条约束（见 docs/architecture/UI-REDESIGN-0.6.0.md D8 与交付说明）。
#include "xinchuang/ui/StatusBar.hpp"

#include <QLabel>
#include <QString>

namespace xc::ui {

StatusBar::StatusBar(QWidget* parent) : QStatusBar(parent) {
    setStyleSheet(QString::fromUtf8(
        "QStatusBar { background: #2b3444; color: #9fb0c6; "
        "border-top: 1px solid #3c4a5e; }"
        "QLabel { background: transparent; color: #9fb0c6; "
        "font-size: 12px; padding: 2px 8px; }"));
    label_ = new QLabel(this);
    label_->setText(QString::fromUtf8("就绪"));
    addWidget(label_, 1);
}

void StatusBar::showStatus(const QString& text) {
    if (label_ != nullptr) {
        label_->setText(text);
    }
}

}  // namespace xc::ui
