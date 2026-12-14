#include "xinchuang/ui/LyricsWidget.hpp"

#include <QLabel>
#include <QSizePolicy>
#include <QString>
#include <QStyle>
#include <QVariant>
#include <QVBoxLayout>

namespace xc::ui {

// 颜色与字号统一由 resources/theme/theme.qss 的 `QWidget#lyricsRoot` 选择器提供，
// 本控件不再自带 setStyleSheet（工程约束：全工程只允许 Theme.cpp 调用 setStyleSheet）。

LyricsWidget::LyricsWidget(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("lyricsRoot"));
    setAttribute(Qt::WA_TranslucentBackground, true);
    layout_ = new QVBoxLayout(this);
    layout_->setContentsMargins(16, 12, 16, 12);
    layout_->setSpacing(6);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    hide();
}

void LyricsWidget::setLyrics(const std::vector<xc::core::LrcLine>& lines) {
    lines_ = lines;
    currentIndex_ = -1;
    relayout();
    setVisible(!lines_.empty());
}

void LyricsWidget::clearLyrics() {
    lines_.clear();
    labels_.clear();
    currentIndex_ = -1;
    hide();
}

bool LyricsWidget::hasLyrics() const noexcept { return !lines_.empty(); }

void LyricsWidget::relayout() {
    while (layout_->count() > 0) {
        QLayoutItem* item = layout_->takeAt(0);
        if (item->widget() != nullptr) {
            delete item->widget();
        }
        delete item;
    }
    labels_.clear();
    labels_.reserve(lines_.size());
    for (const xc::core::LrcLine& line : lines_) {
        auto* label = new QLabel(
            QString::fromUtf8(line.text.c_str()), this);
        label->setProperty("current", QVariant(false));
        label->setWordWrap(true);
        layout_->addWidget(label);
        labels_.push_back(label);
    }
}

void LyricsWidget::updatePosition(double seconds) {
    if (lines_.empty()) {
        return;
    }
    const int index = xc::core::LrcParser::indexAt(lines_, seconds);
    if (index == currentIndex_) {
        return;
    }
    currentIndex_ = index;
    // 以当前行为中心显示最近 5 行，避免歌词过长遮挡画面。
    constexpr int kWindow = 5;
    int begin = index - kWindow / 2;
    if (begin < 0) {
        begin = 0;
    }
    int end = begin + kWindow;
    if (end > static_cast<int>(lines_.size())) {
        end = static_cast<int>(lines_.size());
        begin = end - kWindow;
        if (begin < 0) {
            begin = 0;
        }
    }
    for (std::size_t i = 0; i < labels_.size(); ++i) {
        const bool inWindow = static_cast<int>(i) >= begin && static_cast<int>(i) < end;
        labels_[i]->setVisible(inWindow);
        const bool current = static_cast<int>(i) == index;
        labels_[i]->setProperty("current", QVariant(current));
        labels_[i]->style()->unpolish(labels_[i]);
        labels_[i]->style()->polish(labels_[i]);
        labels_[i]->update();
    }
    adjustSize();
}

}  // namespace xc::ui
