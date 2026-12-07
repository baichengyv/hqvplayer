#include "xinchuang/ui/PlayerControlBar.hpp"

#include <QAbstractItemView>
#include <QComboBox>
#include <QFrame>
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

// 灰蓝色主题：深灰蓝底 + 明亮蓝灰点缀，整体圆润。
// playPauseButton 用 #playPauseButton 选择器做成圆形，stopButton 做成正方形。
// 倍速下拉的白边来自弹出视图的原生 QFrame 边框，下面用 NoFrame + 同色背景消除。
const char* kControlStyle = R"(
QWidget { background: #232a36; }
QPushButton {
    background: #2b3444; color: #e2e9f2; border: 1px solid #3c4a5e;
    border-radius: 12px; padding: 6px 14px; font-size: 13px;
}
QPushButton:hover { background: #3d5f8a; border-color: #9dc0ec; color: #9dc0ec; }
QPushButton:pressed { background: #334d70; }
QPushButton:checked { background: #3d5f8a; color: #ffffff; border-color: #7aa5d8; }
QPushButton#playPauseButton {
    min-width: 44px; max-width: 44px; min-height: 44px; max-height: 44px;
    border-radius: 22px; padding: 0; font-size: 16px;
    background: #3d5f8a; color: #ffffff; border: 1px solid #7aa5d8;
}
QPushButton#playPauseButton:hover { background: #4a72a8; border-color: #9dc0ec; }
QPushButton#stopButton {
    min-width: 38px; max-width: 38px; min-height: 38px; max-height: 38px;
    border-radius: 0px; padding: 0; font-size: 13px;
}
QPushButton#rewindButton, QPushButton#forwardButton {
    min-width: 52px; font-size: 14px;
}
QSlider::groove:horizontal {
    height: 6px; background: #3c4a5e; border-radius: 3px;
}
QSlider::sub-page:horizontal { background: #7aa5d8; border-radius: 3px; }
QSlider::handle:horizontal {
    width: 14px; margin: -5px 0; border-radius: 7px;
    background: #dce6f2; border: 1px solid #7aa5d8;
}
QComboBox {
    background: #2b3444; color: #e2e9f2; border: 1px solid #3c4a5e;
    border-radius: 12px; padding: 5px 10px; font-size: 12px;
}
QComboBox:hover { border-color: #9dc0ec; }
QComboBox::drop-down { border: 0px; width: 18px; }
QComboBox QAbstractItemView {
    background: #2b3444; color: #e2e9f2;
    selection-background-color: #3d5f8a;
    border: 1px solid #3c4a5e; border-radius: 12px;
    outline: 0px; padding: 4px 0px; margin: 0px;
}
QComboBox QAbstractItemView::item { min-height: 24px; padding: 3px 12px; }
QComboBox QAbstractItemView::item:hover { background: #3d5f8a; color: #ffffff; }
QLabel { color: #9fb0c6; font-size: 12px; }
)";

}  // namespace

PlayerControlBar::PlayerControlBar(QWidget* parent) : QWidget(parent) {
    setStyleSheet(QString::fromUtf8(kControlStyle));
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(12, 8, 12, 8);
    layout->setSpacing(8);

    // 布局：快退 | 播放/暂停（圆形）| 快进 | 停止（正方形）| 时间 | 进度 | 倍速 | 音量 | 全屏 | 列表
    // 打开视频入口已移到视频区中央大按钮，控制条不再有打开按钮。
    rewindButton_ = new QPushButton(QStringLiteral("◀◀"), this);
    rewindButton_->setObjectName(QStringLiteral("rewindButton"));
    playPauseButton_ = new QPushButton(QStringLiteral("▶"), this);
    playPauseButton_->setObjectName(QStringLiteral("playPauseButton"));
    playPauseButton_->setCheckable(true);
    forwardButton_ = new QPushButton(QStringLiteral("▶▶"), this);
    forwardButton_->setObjectName(QStringLiteral("forwardButton"));
    stopButton_ = new QPushButton(QStringLiteral("■"), this);
    stopButton_->setObjectName(QStringLiteral("stopButton"));
    fullscreenButton_ = new QPushButton(QStringLiteral("⛶ 全屏"), this);
    listButton_ = new QPushButton(QStringLiteral("☰ 列表"), this);
    seekSlider_ = new QSlider(Qt::Horizontal, this);
    seekSlider_->setRange(0, 1000);
    volumeSlider_ = new QSlider(Qt::Horizontal, this);
    volumeSlider_->setRange(0, 100);
    volumeSlider_->setValue(100);
    volumeSlider_->setFixedWidth(90);
    speedCombo_ = new QComboBox(this);
    speedCombo_->addItem(QStringLiteral("1.0X"), QVariant(1.0));
    speedCombo_->addItem(QStringLiteral("1.25X"), QVariant(1.25));
    speedCombo_->addItem(QStringLiteral("1.5X"), QVariant(1.5));
    speedCombo_->addItem(QStringLiteral("2X"), QVariant(2.0));
    speedCombo_->addItem(QStringLiteral("4X"), QVariant(4.0));
    speedCombo_->addItem(QStringLiteral("8X"), QVariant(8.0));
    speedCombo_->addItem(QStringLiteral("16X"), QVariant(16.0));
    speedCombo_->setCurrentIndex(0);
    // 消除倍速下拉展开时的白边：去掉弹出视图原生边框，背景与面板一致。
    if (speedCombo_->view() != nullptr) {
        speedCombo_->view()->setFrameShape(QFrame::NoFrame);
        speedCombo_->view()->setStyleSheet(QString::fromUtf8(
            "background:#2b3444; color:#e2e9f2; border:0px; "
            "selection-background-color:#3d5f8a; outline:0px;"));
    }
    timeLabel_ = new QLabel(QStringLiteral("00:00 / 00:00"), this);
    timeLabel_->setMinimumWidth(110);

    playPauseButton_->setToolTip(QStringLiteral("播放 / 暂停切换"));
    stopButton_->setToolTip(QStringLiteral("停止"));
    rewindButton_->setToolTip(QStringLiteral("快退 10 秒"));
    forwardButton_->setToolTip(QStringLiteral("快进 10 秒"));
    fullscreenButton_->setToolTip(QStringLiteral("全屏 / 退出全屏"));
    listButton_->setToolTip(QStringLiteral("收起 / 展开右侧列表"));
    speedCombo_->setToolTip(QStringLiteral("播放倍速"));
    volumeSlider_->setToolTip(QStringLiteral("音量"));

    layout->addWidget(rewindButton_);
    layout->addWidget(playPauseButton_);
    layout->addWidget(forwardButton_);
    layout->addWidget(stopButton_);
    layout->addWidget(timeLabel_);
    layout->addWidget(seekSlider_, 1);
    layout->addWidget(speedCombo_);
    layout->addWidget(volumeSlider_);
    layout->addWidget(fullscreenButton_);
    layout->addWidget(listButton_);

    connect(playPauseButton_, &QPushButton::clicked, this, [this]() {
        if (onTogglePlayPause_) onTogglePlayPause_();
    });
    connect(stopButton_, &QPushButton::clicked, this, [this]() {
        if (onStop_) onStop_();
    });
    connect(rewindButton_, &QPushButton::clicked, this, [this]() {
        if (onSeekBy_) onSeekBy_(-10.0);
    });
    connect(forwardButton_, &QPushButton::clicked, this, [this]() {
        if (onSeekBy_) onSeekBy_(10.0);
    });
    connect(fullscreenButton_, &QPushButton::clicked, this, [this]() {
        if (onFullscreen_) onFullscreen_();
    });
    connect(listButton_, &QPushButton::clicked, this, [this]() {
        if (onToggleList_) onToggleList_();
    });
    connect(speedCombo_,
            static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
            this, [this](int index) {
                if (onSpeed_) {
                    onSpeed_(speedCombo_->itemData(index).toDouble());
                }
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

void PlayerControlBar::setCallbacks(VoidCallback onTogglePlayPause,
                                    VoidCallback onStop,
                                    std::function<void(double)> onSeek,
                                    std::function<void(int)> onVolume,
                                    std::function<void(double)> onSeekBy,
                                    VoidCallback onFullscreen,
                                    std::function<void(double)> onSpeed) {
    onTogglePlayPause_ = std::move(onTogglePlayPause);
    onStop_ = std::move(onStop);
    onSeek_ = std::move(onSeek);
    onVolume_ = std::move(onVolume);
    onSeekBy_ = std::move(onSeekBy);
    onFullscreen_ = std::move(onFullscreen);
    onSpeed_ = std::move(onSpeed);
}

void PlayerControlBar::setToggleListCallback(VoidCallback onToggleList) {
    onToggleList_ = std::move(onToggleList);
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
    playing_ = playing;
    playPauseButton_->setChecked(playing);
    playPauseButton_->setText(playing ? QStringLiteral("❚❚")
                                      : QStringLiteral("▶"));
}

void PlayerControlBar::setFullscreenState(bool fullscreen) {
    fullscreenButton_->setText(fullscreen ? QStringLiteral("⛶ 退出全屏")
                                          : QStringLiteral("⛶ 全屏"));
    fullscreenButton_->setChecked(fullscreen);
}

void PlayerControlBar::setListVisibleState(bool visible) {
    listButton_->setText(visible ? QStringLiteral("☰ 列表")
                                 : QStringLiteral("☰ 显示列表"));
}

}  // namespace xc::ui
