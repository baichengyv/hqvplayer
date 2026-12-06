#include "xinchuang/ui/PlayerControlBar.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QString>
#include <QVariant>
#include <Qt>

#include <algorithm>
#include <cmath>
#include <utility>

namespace xc::ui {
namespace {

QString formatSeconds(double seconds) {
    const int total = static_cast<int>(std::floor(seconds));
    const int hours = total / 3600;
    const int minutes = (total % 3600) / 60;
    const int secs = total % 60;
    if (hours > 0) {
        return QStringLiteral("%1:%2:%3")
            .arg(hours, 2, 10, QLatin1Char('0'))
            .arg(minutes, 2, 10, QLatin1Char('0'))
            .arg(secs, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2")
        .arg(minutes, 2, 10, QLatin1Char('0'))
        .arg(secs, 2, 10, QLatin1Char('0'));
}

// 简洁深色样式：PotPlayer 的紧凑controls + 快播的浅色点缀。
const char* kControlStyle = R"(
QWidget { background: #1b1b1f; }
QPushButton {
    background: #2b2b31; color: #e6e6e8; border: 1px solid #3a3a42;
    border-radius: 6px; padding: 5px 12px; font-size: 13px;
}
QPushButton:hover { background: #3a3a44; border-color: #5a90ff; }
QPushButton:pressed { background: #22407a; }
QPushButton:checked { background: #3a6fd8; color: #ffffff; }
QSlider::groove:horizontal {
    height: 5px; background: #3a3a42; border-radius: 3px;
}
QSlider::sub-page:horizontal { background: #5a90ff; border-radius: 3px; }
QSlider::handle:horizontal {
    width: 14px; margin: -5px 0; border-radius: 7px;
    background: #e6e6e8; border: 1px solid #8aa8ff;
}
QLabel { color: #b9b9c2; font-size: 12px; }
)";

}  // namespace

PlayerControlBar::PlayerControlBar(QWidget* parent) : QWidget(parent) {
    setStyleSheet(QString::fromUtf8(kControlStyle));
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(10, 6, 10, 6);
    layout->setSpacing(8);

    openButton_ = new QPushButton(QStringLiteral("打开"), this);
    playButton_ = new QPushButton(QStringLiteral("▶ 播放"), this);
    pauseButton_ = new QPushButton(QStringLiteral("❚❚ 暂停"), this);
    stopButton_ = new QPushButton(QStringLiteral("■ 停止"), this);
    seekSlider_ = new QSlider(Qt::Horizontal, this);
    seekSlider_->setRange(0, 1000);
    volumeSlider_ = new QSlider(Qt::Horizontal, this);
    volumeSlider_->setRange(0, 100);
    volumeSlider_->setValue(100);
    volumeSlider_->setFixedWidth(90);
    timeLabel_ = new QLabel(QStringLiteral("00:00 / 00:00"), this);
    timeLabel_->setMinimumWidth(110);

    openButton_->setToolTip(QStringLiteral("打开本地视频文件"));
    playButton_->setToolTip(QStringLiteral("播放"));
    pauseButton_->setToolTip(QStringLiteral("暂停"));
    stopButton_->setToolTip(QStringLiteral("停止"));
    volumeSlider_->setToolTip(QStringLiteral("音量"));

    layout->addWidget(openButton_);
    layout->addWidget(playButton_);
    layout->addWidget(pauseButton_);
    layout->addWidget(stopButton_);
    layout->addWidget(timeLabel_);
    layout->addWidget(seekSlider_, 1);
    layout->addWidget(volumeSlider_);

    connect(openButton_, &QPushButton::clicked, this, [this]() {
        if (onOpenFile_) onOpenFile_();
    });
    connect(playButton_, &QPushButton::clicked, this, [this]() {
        if (onPlay_) onPlay_();
    });
    connect(pauseButton_, &QPushButton::clicked, this, [this]() {
        if (onPause_) onPause_();
    });
    connect(stopButton_, &QPushButton::clicked, this, [this]() {
        if (onStop_) onStop_();
    });
    connect(seekSlider_, &QSlider::sliderPressed, this,
            [this]() { sliderDragging_ = true; });
    connect(seekSlider_, &QSlider::sliderReleased, this, [this]() {
        sliderDragging_ = false;
        if (onSeek_) {
            const double duration =
                seekSlider_->property("duration").toDouble();
            onSeek_(static_cast<double>(seekSlider_->value()) / 1000.0 *
                    std::max(0.0, duration));
        }
    });
    connect(volumeSlider_, &QSlider::valueChanged, this, [this](int value) {
        if (onVolume_) onVolume_(value);
    });
}

void PlayerControlBar::setCallbacks(VoidCallback onPlay, VoidCallback onPause,
                                    VoidCallback onStop,
                                    std::function<void(double)> onSeek,
                                    std::function<void(int)> onVolume) {
    onPlay_ = std::move(onPlay);
    onPause_ = std::move(onPause);
    onStop_ = std::move(onStop);
    onSeek_ = std::move(onSeek);
    onVolume_ = std::move(onVolume);
}

void PlayerControlBar::setOpenFileCallback(VoidCallback onOpenFile) {
    onOpenFile_ = std::move(onOpenFile);
}

void PlayerControlBar::updatePosition(double positionSec, double durationSec) {
    timeLabel_->setText(formatSeconds(positionSec) + QStringLiteral(" / ") +
                        formatSeconds(durationSec));
    seekSlider_->setProperty("duration", QVariant(durationSec));
    if (!sliderDragging_) {
        int value = 0;
        if (durationSec > 0.0) {
            const double ratio = positionSec / durationSec;
            value = static_cast<int>(std::round(ratio * 1000.0));
        }
        seekSlider_->setValue(std::max(0, std::min(1000, value)));
    }
}

void PlayerControlBar::setPlayingState(bool playing) {
    playButton_->setChecked(playing);
    pauseButton_->setChecked(!playing);
}

}  // namespace xc::ui
