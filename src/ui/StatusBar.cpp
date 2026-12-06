#include "xinchuang/ui/StatusBar.hpp"

#include <QLabel>

namespace xc::ui {

StatusBar::StatusBar(QWidget* parent) : QStatusBar(parent) {
    label_ = new QLabel(this);
    label_->setText("就绪");
    addWidget(label_, 1);
}

void StatusBar::showStatus(const QString& text) {
    if (label_ != nullptr) {
        label_->setText(text);
    }
}

}  // namespace xc::ui
