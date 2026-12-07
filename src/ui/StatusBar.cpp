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
