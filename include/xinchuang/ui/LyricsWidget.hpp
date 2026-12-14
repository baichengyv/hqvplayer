#pragma once

#include <QWidget>

#include <string>
#include <vector>

#include "xinchuang/core/LrcParser.hpp"

class QLabel;
class QVBoxLayout;

namespace xc::ui {

// 歌词显示层：覆盖在视频区上方的半透明控件，显示同名 .lrc 的同步歌词。
// 当前行高亮，上下文行淡出；无歌词时自动隐藏。
class LyricsWidget : public QWidget {
public:
    explicit LyricsWidget(QWidget* parent = nullptr);

    void setLyrics(const std::vector<xc::core::LrcLine>& lines);
    void clearLyrics();
    bool hasLyrics() const noexcept;

    // 由播放进度驱动，刷新当前高亮行。
    void updatePosition(double seconds);

private:
    void relayout();

    QVBoxLayout* layout_{nullptr};
    std::vector<xc::core::LrcLine> lines_;
    std::vector<QLabel*> labels_;
    int currentIndex_{-1};
};

}  // namespace xc::ui
