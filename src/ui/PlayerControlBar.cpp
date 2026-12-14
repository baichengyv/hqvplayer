#include "xinchuang/ui/PlayerControlBar.hpp"

#include <QAction>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPaintEvent>
#include <QPoint>
#include <QResizeEvent>
#include <QSize>
#include <QSlider>
#include <QSpacerItem>
#include <QStyle>
#include <QString>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariant>

#include <algorithm>
#include <cmath>

#include "xinchuang/ui/IconFactory.hpp"
#include "xinchuang/ui/SeekSlider.hpp"
#include "xinchuang/ui/Theme.hpp"

namespace xc::ui {
namespace {

// ---- 降级用到的尺寸档位 ----
// 常规档与设计稿一致；压缩档在「控制栏只剩约 320px」（窗口 640 宽且侧栏展开）时启用，
// 保证左侧 6 键 + 静音 + 更多仍能放下且按钮间距不小于 4px。
constexpr int kNormalMarginH = 20;
constexpr int kTightMarginH = 8;
constexpr int kNormalSpacing = 6;
constexpr int kTightSpacing = 4;
constexpr int kNormalGroupGap = 14;
constexpr int kTightGroupGap = 4;
constexpr int kNormalToolGap = 6;
constexpr int kTightToolGap = 4;

constexpr int kNormalFrameButton = 40;
constexpr int kTightFrameButton = 32;
constexpr int kNormalSmallButton = 34;
constexpr int kTightSmallButton = 28;
constexpr int kNormalMuteButton = 32;
constexpr int kTightMuteButton = 28;
constexpr int kNormalPlayButton = 44;
constexpr int kTightPlayButton = 36;
constexpr int kCompactPlayButton = 36;

constexpr int kNormalVolumeWidth = 62;
constexpr int kCompactVolumeWidth = 44;
constexpr int kSpeedButtonWidth = 44;
constexpr int kBadgeMinWidth = 52;

// 降级级别上限：0=完整，1..5=逐级隐藏右侧功能键，6=只剩静音+更多，7=再压缩尺寸。
constexpr int kMaxHideLevel = 6;
constexpr int kTightLevel = 7;

QString formatSeconds(double seconds) {
    const int total = static_cast<int>(std::floor(seconds < 0.0 ? 0.0 : seconds));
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

QString formatSpeed(double speed) {
    // 设计稿固定写 "1.0x"（不是 1x）；其余整数倍速用 2x / 4x / 8x / 16x。
    if (std::fabs(speed - 1.0) < 1e-6) {
        return QStringLiteral("1.0x");
    }
    if (std::fabs(speed - std::round(speed)) < 1e-6) {
        return QStringLiteral("%1x").arg(static_cast<int>(std::lround(speed)));
    }
    QString text = QString::number(speed, 'f', 2);
    while (text.endsWith(QLatin1Char('0'))) {
        text.chop(1);
    }
    if (text.endsWith(QLatin1Char('.'))) {
        text.chop(1);
    }
    return text + QStringLiteral("x");
}

}  // namespace

PlayerControlBar::PlayerControlBar(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("controlBar"));
    setAttribute(Qt::WA_StyledBackground, true);
    setFocusPolicy(Qt::NoFocus);
    setFixedHeight(Theme::tokens().controlBarHeight);

    root_ = new QVBoxLayout(this);
    root_->setContentsMargins(kNormalMarginH, 16, kNormalMarginH, 16);
    root_->setSpacing(4);

    // ---- 上行：时间 / 进度 / 总时长 ----
    auto* row1 = new QHBoxLayout();
    row1->setContentsMargins(0, 0, 0, 0);
    row1->setSpacing(12);
    timeCurrent_ = new QLabel(QStringLiteral("00:00"), this);
    timeCurrent_->setObjectName(QStringLiteral("timeCurrent"));
    timeCurrent_->setFixedWidth(44);
    timeCurrent_->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    seek_ = new SeekSlider(this);
    timeTotal_ = new QLabel(QStringLiteral("00:00"), this);
    timeTotal_->setObjectName(QStringLiteral("timeTotal"));
    timeTotal_->setFixedWidth(44);
    timeTotal_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    row1->addWidget(timeCurrent_, 0);
    row1->addWidget(seek_, 1);
    row1->addWidget(timeTotal_, 0);
    root_->addLayout(row1);

    // ---- 下行：左侧 6 个播放键 + 右侧工具组 ----
    row2_ = new QHBoxLayout();
    row2_->setContentsMargins(0, 0, 0, 0);
    row2_->setSpacing(kNormalSpacing);

    const ThemeTokens& tokens = Theme::tokens();
    // 0.7.0：外侧一对（播放键左右）语义改为快退/快进；逐帧步进移入「⋯」菜单。
    prevFrame_ = makeButton(QStringLiteral("prevFrameButton"), kNormalFrameButton,
                            tokens.iconSizeControl - 4);
    prevFrame_->setToolTip(QString::fromUtf8("快退 10 秒"));
    play_ = makeButton(QStringLiteral("playButton"), kNormalPlayButton,
                       tokens.iconSizeControl - 2);
    // 0.6.1：停止键上栏，尺寸与 prevItem_/nextItem_ 同档（34 / 18px 图标），
    // 插在播放与快进之间 → [快退][播放][停止][快进]。
    stop_ = makeButton(QStringLiteral("stopButton"), kNormalSmallButton,
                       tokens.iconSizeSmall + 2);
    stop_->setToolTip(QString::fromUtf8("停止播放（清空画面）"));
    nextFrame_ = makeButton(QStringLiteral("nextFrameButton"), kNormalFrameButton,
                            tokens.iconSizeControl - 4);
    nextFrame_->setToolTip(QString::fromUtf8("快进 10 秒"));
    prevItem_ = makeButton(QStringLiteral("prevItemButton"), kNormalSmallButton,
                           tokens.iconSizeSmall + 2);
    prevItem_->setToolTip(QString::fromUtf8("上一个"));
    nextItem_ = makeButton(QStringLiteral("nextItemButton"), kNormalSmallButton,
                           tokens.iconSizeSmall + 2);
    nextItem_->setToolTip(QString::fromUtf8("下一个"));

    mute_ = makeButton(QStringLiteral("muteButton"), kNormalMuteButton,
                       tokens.iconSizeNormal - 2);
    speed_ = new QToolButton(this);
    speed_->setObjectName(QStringLiteral("speedButton"));
    speed_->setProperty("xcNoDrag", true);
    speed_->setToolButtonStyle(Qt::ToolButtonTextOnly);
    speed_->setText(QStringLiteral("1.0x"));
    speed_->setFixedSize(kSpeedButtonWidth, 28);
    speed_->setCursor(Qt::PointingHandCursor);
    speed_->setFocusPolicy(Qt::NoFocus);
    speed_->setToolTip(QStringLiteral("播放倍速"));

    resolution_ = new QToolButton(this);
    resolution_->setObjectName(QStringLiteral("badgeButton"));
    resolution_->setProperty("xcNoDrag", true);
    resolution_->setToolButtonStyle(Qt::ToolButtonTextOnly);
    resolution_->setText(QStringLiteral("--"));
    resolution_->setFixedHeight(24);
    resolution_->setMinimumWidth(kBadgeMinWidth);
    resolution_->setCursor(Qt::PointingHandCursor);
    resolution_->setFocusPolicy(Qt::NoFocus);
    resolution_->setToolTip(QStringLiteral("点击查看视频分辨率与帧率"));

    fullscreen_ = makeButton(QStringLiteral("fullscreenButton"), kNormalSmallButton,
                             tokens.iconSizeSmall + 2);
    playlist_ = makeButton(QStringLiteral("playlistButton"), kNormalSmallButton,
                           tokens.iconSizeSmall + 2);
    pip_ = makeButton(QStringLiteral("pipButton"), kNormalSmallButton,
                      tokens.iconSizeSmall + 2);
    more_ = makeButton(QStringLiteral("moreButton"), kNormalSmallButton,
                       tokens.iconSizeSmall + 2);

    volume_ = new QSlider(Qt::Horizontal, this);
    volume_->setObjectName(QStringLiteral("volumeSlider"));
    volume_->setProperty("xcNoDrag", true);
    volume_->setRange(0, 100);
    volume_->setValue(100);
    volume_->setFixedWidth(kNormalVolumeWidth);
    volume_->setFixedHeight(20);
    volume_->setFocusPolicy(Qt::NoFocus);
    volume_->setToolTip(QStringLiteral("音量"));

    row2_->addWidget(prevFrame_);
    row2_->addWidget(play_);
    row2_->addWidget(stop_);
    row2_->addWidget(nextFrame_);
    // 显式间隔用 QSpacerItem 插进布局（QBoxLayout::insertSpacing 返回 void，
    // 拿不到句柄）：压缩模式下要能把 14px 收成 4px。
    const auto insertGap = [this](int width) -> QSpacerItem* {
        auto* spacer = new QSpacerItem(width, 0, QSizePolicy::Fixed, QSizePolicy::Minimum);
        row2_->insertItem(row2_->count(), spacer);
        return spacer;
    };
    leftGroupGap_ = insertGap(kNormalGroupGap);
    row2_->addWidget(prevItem_);
    row2_->addWidget(nextItem_);
    row2_->addStretch(1);
    row2_->addWidget(mute_);
    row2_->addWidget(volume_);
    speedGap_ = insertGap(kNormalToolGap);
    row2_->addWidget(speed_);
    badgeGap_ = insertGap(kNormalToolGap);
    row2_->addWidget(resolution_);
    fullscreenGap_ = insertGap(kNormalToolGap);
    row2_->addWidget(fullscreen_);
    row2_->addWidget(playlist_);
    row2_->addWidget(pip_);
    row2_->addWidget(more_);
    root_->addLayout(row2_, 1);

    // ---- 图标三态着色 ----
    const QColor idle = tokens.iconIdle;
    const QColor hover = tokens.iconHover;
    const QColor on = tokens.iconHover;
    // 图标沿用现有 Glyph（外侧 PrevFrame/NextFrame，内侧 PrevItem/NextItem），
    // 与用户截图一致；只是语义对调。
    prevFrame_->setIcon(IconFactory::icon(Glyph::PrevFrame, prevFrame_->iconSize().width(),
                                          idle, hover, on));
    nextFrame_->setIcon(IconFactory::icon(Glyph::NextFrame, nextFrame_->iconSize().width(),
                                          idle, hover, on));
    play_->setIcon(IconFactory::icon(Glyph::Play, play_->iconSize().width(), tokens.iconHover,
                                     tokens.iconHover, tokens.iconHover));
    // 停止键的着色与可点状态由 refreshStopEnabled() 统一负责（初始无媒体 → 置灰）。
    refreshStopEnabled();
    prevItem_->setIcon(IconFactory::icon(Glyph::PrevItem, prevItem_->iconSize().width(), idle,
                                         hover, on));
    nextItem_->setIcon(IconFactory::icon(Glyph::NextItem, nextItem_->iconSize().width(), idle,
                                         hover, on));
    fullscreen_->setIcon(IconFactory::icon(Glyph::FullscreenEnter,
                                           fullscreen_->iconSize().width(), idle, hover, on));
    playlist_->setIcon(IconFactory::icon(Glyph::Playlist, playlist_->iconSize().width(), idle,
                                         hover, on));
    pip_->setIcon(IconFactory::icon(Glyph::Pip, pip_->iconSize().width(), idle, hover, on));
    more_->setIcon(IconFactory::icon(Glyph::More, more_->iconSize().width(), idle, hover, on));
    applyVolumeIcon();
    seek_->setToolTip(QStringLiteral("进度（点击或拖动定位）"));

    // ---- 接线 ----
    // 0.7.0：外侧一对键改为快退/快进；逐帧步进只剩「⋯」菜单入口。
    connect(prevFrame_, &QToolButton::clicked, this, [this]() {
        if (callbacks_.onRewind) callbacks_.onRewind();
    });
    connect(nextFrame_, &QToolButton::clicked, this, [this]() {
        if (callbacks_.onForward) callbacks_.onForward();
    });
    connect(play_, &QToolButton::clicked, this, [this]() {
        if (callbacks_.onTogglePlayPause) callbacks_.onTogglePlayPause();
    });
    // 停止键：走与 0.5.x「停止播放」完全相同的既有回调，不新增行为分支。
    connect(stop_, &QToolButton::clicked, this, [this]() {
        if (callbacks_.onStop) callbacks_.onStop();
    });
    connect(prevItem_, &QToolButton::clicked, this, [this]() {
        if (callbacks_.onPrevItem) callbacks_.onPrevItem();
    });
    connect(nextItem_, &QToolButton::clicked, this, [this]() {
        if (callbacks_.onNextItem) callbacks_.onNextItem();
    });
    connect(mute_, &QToolButton::clicked, this, [this]() {
        if (callbacks_.onMute) callbacks_.onMute();
    });
    connect(fullscreen_, &QToolButton::clicked, this, [this]() {
        if (callbacks_.onFullscreen) callbacks_.onFullscreen();
    });
    connect(playlist_, &QToolButton::clicked, this, [this]() {
        if (callbacks_.onTogglePlaylist) callbacks_.onTogglePlaylist();
    });
    connect(pip_, &QToolButton::clicked, this, [this]() {
        if (callbacks_.onPip) callbacks_.onPip();
    });
    connect(seek_, &SeekSlider::seekRequested, this, [this](double seconds) {
        if (callbacks_.onSeek) callbacks_.onSeek(seconds);
    });
    connect(volume_, &QSlider::valueChanged, this, [this](int value) {
        volumeValue_ = value;
        if (volumeValue_ > 0 && muted_) {
            muted_ = false;
        }
        applyVolumeIcon();
        if (callbacks_.onVolume) callbacks_.onVolume(value);
    });
    connect(resolution_, &QToolButton::clicked, this, [this]() {
        emit resolutionLabelClicked();
        if (callbacks_.onResolutionInfo) callbacks_.onResolutionInfo();
    });

    buildSpeedMenu();
    buildMoreMenu();

    connect(speed_, &QToolButton::clicked, this, [this]() {
        popupAbove(speedMenu_, speed_);
    });
    connect(more_, &QToolButton::clicked, this, [this]() { popupAbove(moreMenu_, more_); });

    applyResponsiveLayout();
}

QToolButton* PlayerControlBar::makeButton(const QString& objectName, int size, int iconSize) {
    auto* button = new QToolButton(this);
    button->setObjectName(objectName);
    button->setProperty("xcNoDrag", true);
    button->setIconSize(QSize(iconSize, iconSize));
    button->setFixedSize(size, size);
    button->setCursor(Qt::PointingHandCursor);
    button->setFocusPolicy(Qt::NoFocus);
    button->setAttribute(Qt::WA_Hover, true);
    button->setToolButtonStyle(Qt::ToolButtonIconOnly);
    button->setAutoRaise(false);
    return button;
}

void PlayerControlBar::populateSpeedMenu(QMenu* menu) {
    if (menu == nullptr) {
        return;
    }
    const double speeds[] = {1.0, 1.25, 1.5, 2.0, 4.0, 8.0, 16.0};
    for (double value : speeds) {
        QAction* action = menu->addAction(formatSpeed(value));
        action->setData(QVariant(value));
        action->setCheckable(true);
        action->setChecked(std::fabs(value - 1.0) < 1e-6);
        connect(action, &QAction::triggered, this, [this, value]() {
            setSpeedLabel(value);
            if (callbacks_.onSpeed) callbacks_.onSpeed(value);
        });
    }
}

void PlayerControlBar::buildSpeedMenu() {
    speedMenu_ = new QMenu(this);
    speedMenu_->setObjectName(QStringLiteral("speedMenu"));
    populateSpeedMenu(speedMenu_);
}

void PlayerControlBar::buildMoreMenu() {
    moreMenu_ = new QMenu(this);
    moreMenu_->setObjectName(QStringLiteral("moreMenu"));

    // 0.7.0：逐帧步进从控制栏外侧键移到菜单（外侧键已改为快退/快进）。
    menuPrevFrame_ = moreMenu_->addAction(QString::fromUtf8("上一帧"));
    menuPrevFrame_->setToolTip(QString::fromUtf8("暂停并后退一帧"));
    menuNextFrame_ = moreMenu_->addAction(QString::fromUtf8("下一帧"));
    menuNextFrame_->setToolTip(QString::fromUtf8("暂停并前进一帧"));
    connect(menuPrevFrame_, &QAction::triggered, this, [this]() {
        if (callbacks_.onPrevFrame) callbacks_.onPrevFrame();
    });
    connect(menuNextFrame_, &QAction::triggered, this, [this]() {
        if (callbacks_.onNextFrame) callbacks_.onNextFrame();
    });
    moreMenu_->addSeparator();

    // 0.6.1：「停止播放」已提到控制栏上做可见按钮，菜单里不再重复；
    // 截图与批量抽帧仍收在这里，功能一个不丢。
    QAction* snapshotAction = moreMenu_->addAction(QString::fromUtf8("截图保存"));
    QAction* batchAction = moreMenu_->addAction(QString::fromUtf8("批量抽帧…"));
    snapshotAction->setToolTip(QString::fromUtf8("抽取当前画面为 PNG 图片"));
    batchAction->setToolTip(QString::fromUtf8("按区间与帧率批量导出 PNG 帧"));
    connect(snapshotAction, &QAction::triggered, this, [this]() {
        if (callbacks_.onSnapshot) callbacks_.onSnapshot();
    });
    connect(batchAction, &QAction::triggered, this, [this]() {
        if (callbacks_.onBatch) callbacks_.onBatch();
    });
    moreMenu_->addSeparator();

    // ---- 以下入口只在对应控件被窄模式/迷你窗隐藏时才显示 ----
    // 倍速：单独建一份子菜单（不复用按钮的 speedMenu_，避免一个 QMenu
    // 既当子菜单又当独立弹窗）。
    moreSpeedMenu_ = new QMenu(moreMenu_);
    moreSpeedMenu_->setObjectName(QStringLiteral("moreSpeedMenu"));
    populateSpeedMenu(moreSpeedMenu_);
    menuSpeedSub_ = moreMenu_->addMenu(moreSpeedMenu_);
    menuSpeedSub_->setText(QString::fromUtf8("播放倍速"));

    QMenu* volumeMenu = moreMenu_->addMenu(QString::fromUtf8("音量"));
    const int volumeSteps[] = {0, 20, 40, 60, 80, 100};
    for (int value : volumeSteps) {
        QAction* action = volumeMenu->addAction(QStringLiteral("%1%").arg(value));
        connect(action, &QAction::triggered, this, [this, value]() {
            setVolumeValue(value);
            if (callbacks_.onVolume) callbacks_.onVolume(value);
        });
    }
    menuVolumeSub_ = volumeMenu->menuAction();

    menuResolution_ = moreMenu_->addAction(QString::fromUtf8("分辨率与帧率"));
    connect(menuResolution_, &QAction::triggered, this, [this]() {
        emit resolutionLabelClicked();
        if (callbacks_.onResolutionInfo) callbacks_.onResolutionInfo();
    });

    menuPip_ = moreMenu_->addAction(QString::fromUtf8("迷你窗口（画中画）"));
    connect(menuPip_, &QAction::triggered, this, [this]() {
        if (callbacks_.onPip) callbacks_.onPip();
    });

    menuPlaylist_ = moreMenu_->addAction(QString::fromUtf8("显示 / 隐藏右侧列表"));
    connect(menuPlaylist_, &QAction::triggered, this, [this]() {
        if (callbacks_.onTogglePlaylist) callbacks_.onTogglePlaylist();
    });

    updateMoreMenuForLevel();
}

void PlayerControlBar::popupAbove(QMenu* menu, QWidget* anchor) {
    if (menu == nullptr || anchor == nullptr) {
        return;
    }
    // 控制栏贴着窗口底边，向下弹会出屏，统一向上弹。
    const int width = std::max(160, anchor->width() + 40);
    menu->setMinimumWidth(width);
    const QPoint anchorTopLeft = anchor->mapToGlobal(QPoint(0, 0));
    const int menuHeight = menu->sizeHint().height();
    menu->exec(QPoint(anchorTopLeft.x() - 20, anchorTopLeft.y() - menuHeight - 6));
}

void PlayerControlBar::setCallbacks(Callbacks callbacks) {
    callbacks_ = std::move(callbacks);
}

void PlayerControlBar::setPlayingState(bool playing) {
    playing_ = playing;
    // 进入播放态即说明媒体确实打开了（时长未知的流也覆盖到），停止键随即可点。
    if (playing) {
        mediaLoaded_ = true;
    }
    refreshStopEnabled();
    const int iconSize = play_->iconSize().width();
    const ThemeTokens& tokens = Theme::tokens();
    play_->setIcon(IconFactory::icon(playing ? Glyph::Pause : Glyph::Play, iconSize,
                                     tokens.iconHover, tokens.iconHover, tokens.iconHover));
    play_->setToolTip(playing ? QString::fromUtf8("暂停") : QString::fromUtf8("播放"));
}

void PlayerControlBar::setFullscreenState(bool fullscreen) {
    fullscreenState_ = fullscreen;
    const int iconSize = fullscreen_->iconSize().width();
    const ThemeTokens& tokens = Theme::tokens();
    fullscreen_->setIcon(IconFactory::icon(
        fullscreen ? Glyph::FullscreenExit : Glyph::FullscreenEnter, iconSize, tokens.iconIdle,
        tokens.iconHover, tokens.iconHover));
    fullscreen_->setToolTip(fullscreen ? QString::fromUtf8("退出全屏")
                                       : QString::fromUtf8("全屏"));
}

void PlayerControlBar::setPlaylistVisibleState(bool visible) {
    listVisible_ = visible;
    playlist_->setToolTip(visible ? QString::fromUtf8("收起右侧列表")
                                  : QString::fromUtf8("展开右侧列表"));
}

void PlayerControlBar::setPipState(bool on) {
    pipState_ = on;
    pip_->setToolTip(on ? QString::fromUtf8("退出迷你窗口（画中画）")
                        : QString::fromUtf8("迷你窗口（画中画）"));
    if (menuPip_ != nullptr) {
        menuPip_->setText(on ? QString::fromUtf8("退出迷你窗口（画中画）")
                             : QString::fromUtf8("迷你窗口（画中画）"));
    }
}

void PlayerControlBar::setSpeedLabel(double speed) {
    speedValue_ = speed;
    speed_->setText(formatSpeed(speed));
    QMenu* const menus[] = {speedMenu_, moreSpeedMenu_};
    for (QMenu* menu : menus) {
        if (menu == nullptr) {
            continue;
        }
        const QList<QAction*> actions = menu->actions();
        for (QAction* action : actions) {
            action->setChecked(std::fabs(action->data().toDouble() - speed) < 1e-6);
        }
    }
}

void PlayerControlBar::setVolumeValue(int volume) {
    volumeValue_ = std::max(0, std::min(100, volume));
    if (volume_->value() != volumeValue_) {
        volume_->blockSignals(true);
        volume_->setValue(volumeValue_);
        volume_->blockSignals(false);
    }
    applyVolumeIcon();
}

void PlayerControlBar::setMutedState(bool muted) {
    muted_ = muted;
    applyVolumeIcon();
}

void PlayerControlBar::refreshStopEnabled() {
    if (stop_ == nullptr) {
        return;
    }
    const ThemeTokens& tokens = Theme::tokens();
    const int iconSize = stop_->iconSize().width();
    // 置灰用低透明度而不是另起一套色值：同一份 QPainterPath 画两遍，
    // 90/255 的不透明度叠在 #242426 的栏底上即呈现为灰（不引入新令牌）。
    QColor idle = tokens.iconIdle;
    if (!mediaLoaded_) {
        idle.setAlpha(90);
    }
    stop_->setIcon(IconFactory::icon(Glyph::Stop, iconSize, idle, tokens.iconHover,
                                     tokens.iconHover));
    // setEnabled(false) 同时屏蔽 hover/press 与 clicked 信号，避免无媒体时误触。
    stop_->setEnabled(mediaLoaded_);
}

void PlayerControlBar::applyVolumeIcon() {
    if (mute_ == nullptr) {
        return;
    }
    Glyph glyph = Glyph::VolumeHigh;
    if (muted_ || volumeValue_ <= 0) {
        glyph = Glyph::VolumeMute;
    } else if (volumeValue_ < 50) {
        glyph = Glyph::VolumeLow;
    }
    const int iconSize = mute_->iconSize().width();
    const ThemeTokens& tokens = Theme::tokens();
    mute_->setIcon(IconFactory::icon(glyph, iconSize, tokens.iconIdle, tokens.iconHover,
                                     tokens.iconHover));
    mute_->setToolTip(muted_ || volumeValue_ <= 0 ? QString::fromUtf8("取消静音")
                                                  : QString::fromUtf8("静音"));
}

void PlayerControlBar::setResolutionText(const QString& text) {
    if (resolution_ != nullptr) {
        resolution_->setText(text);
    }
}

// ===================== 0.7.0：按可用宽度分级降级 =====================

int PlayerControlBar::requiredWidthForLevel(int level, bool tight) const {
    const int margin = tight ? kTightMarginH : kNormalMarginH;
    const int gap = tight ? kTightSpacing : kNormalSpacing;
    const int groupGap = tight ? kTightGroupGap : kNormalGroupGap;
    const int toolGap = tight ? kTightToolGap : kNormalToolGap;
    const int frameSize = tight ? kTightFrameButton : kNormalFrameButton;
    const int smallSize = tight ? kTightSmallButton : kNormalSmallButton;
    const int muteSize = tight ? kTightMuteButton : kNormalMuteButton;
    const int playSize = tight ? kTightPlayButton
                               : (compact_ ? kCompactPlayButton : kNormalPlayButton);

    // 右侧各键在当前级别下是否保留。隐藏优先级（先 → 后）：
    // 音量滑条 → 分辨率徽标 → 画中画 → 倍速 → 列表键 → 「⋯」永远保留。
    // 音量滑条不受 compact_ 影响：迷你窗（0.6.1 起）就保留 44px 的音量滑条，
    // 0.7.0 若把它一起隐藏，迷你窗只剩静音键，等于功能倒退。
    const bool showVolume = level < 1;
    const bool showBadge = !compact_ && level < 2;
    const bool showPip = level < 3;
    const bool showSpeed = !compact_ && level < 4;
    const bool showPlaylist = !compact_ && level < 5;
    // 迷你窗固定隐藏左侧 6 键里的 5 个（保留播放键）与全屏键。
    const bool showFrameKeys = !compact_;
    const bool showFullscreen = !compact_;

    int total = 0;
    int items = 0;
    const auto add = [&total, &items](int width) {
        total += width;
        ++items;
    };

    if (showFrameKeys) {
        add(frameSize);
    }
    add(playSize);
    if (showFrameKeys) {
        add(smallSize);
        add(frameSize);
        add(groupGap);
        add(smallSize);
        add(smallSize);
    }
    add(0);  // addStretch(1)：占 0 宽，但仍算一个布局项（两侧各留一个间距）
    add(muteSize);
    if (showVolume) {
        add(compact_ ? kCompactVolumeWidth : kNormalVolumeWidth);
    }
    add(toolGap);
    if (showSpeed) {
        add(kSpeedButtonWidth);
    }
    add(toolGap);
    if (showBadge) {
        add(std::max(kBadgeMinWidth, resolution_ != nullptr
                                          ? resolution_->sizeHint().width()
                                          : kBadgeMinWidth));
    }
    add(toolGap);
    if (showFullscreen) {
        add(smallSize);
    }
    if (showPlaylist) {
        add(smallSize);
    }
    if (showPip) {
        add(smallSize);
    }
    add(smallSize);  // 「⋯」更多键：任何宽度都保留

    if (items > 1) {
        total += (items - 1) * gap;
    }
    return total + margin * 2;
}

void PlayerControlBar::applyButtonSizes(bool tight) {
    const ThemeTokens& tokens = Theme::tokens();
    const int frameSize = tight ? kTightFrameButton : kNormalFrameButton;
    const int smallSize = tight ? kTightSmallButton : kNormalSmallButton;
    const int muteSize = tight ? kTightMuteButton : kNormalMuteButton;
    const int playSize = compact_ ? kCompactPlayButton
                                  : (tight ? kTightPlayButton : kNormalPlayButton);

    const auto applySize = [](QToolButton* button, int size, int iconSize) {
        if (button == nullptr) {
            return;
        }
        button->setFixedSize(size, size);
        button->setIconSize(QSize(iconSize, iconSize));
    };
    applySize(prevFrame_, frameSize, tokens.iconSizeControl - (tight ? 6 : 4));
    applySize(nextFrame_, frameSize, tokens.iconSizeControl - (tight ? 6 : 4));
    applySize(play_, playSize, tokens.iconSizeControl - (tight ? 6 : 2));
    applySize(stop_, smallSize, tokens.iconSizeSmall + (tight ? 0 : 2));
    applySize(prevItem_, smallSize, tokens.iconSizeSmall + (tight ? 0 : 2));
    applySize(nextItem_, smallSize, tokens.iconSizeSmall + (tight ? 0 : 2));
    applySize(mute_, muteSize, tokens.iconSizeNormal - (tight ? 6 : 2));
    applySize(fullscreen_, smallSize, tokens.iconSizeSmall + (tight ? 0 : 2));
    applySize(playlist_, smallSize, tokens.iconSizeSmall + (tight ? 0 : 2));
    applySize(pip_, smallSize, tokens.iconSizeSmall + (tight ? 0 : 2));
    applySize(more_, smallSize, tokens.iconSizeSmall + (tight ? 0 : 2));

    if (play_ != nullptr) {
        // 圆角半径写在 QSS 里（工程唯一 setStyleSheet 点），这里只切属性并
        // 重新 polish，让缩小后的圆角生效。
        play_->setProperty("compact", playSize < kNormalPlayButton);
        play_->style()->unpolish(play_);
        play_->style()->polish(play_);
    }
    if (root_ != nullptr) {
        const int margin = tight ? kTightMarginH : kNormalMarginH;
        root_->setContentsMargins(margin, 16, margin, 16);
    }
    if (row2_ != nullptr) {
        row2_->setSpacing(tight ? kTightSpacing : kNormalSpacing);
    }
    const auto applySpacer = [](QSpacerItem* spacer, int width) {
        if (spacer == nullptr) {
            return;
        }
        spacer->changeSize(width, 0, QSizePolicy::Fixed, QSizePolicy::Minimum);
    };
    applySpacer(leftGroupGap_, tight ? kTightGroupGap : kNormalGroupGap);
    applySpacer(speedGap_, tight ? kTightToolGap : kNormalToolGap);
    applySpacer(badgeGap_, tight ? kTightToolGap : kNormalToolGap);
    applySpacer(fullscreenGap_, tight ? kTightToolGap : kNormalToolGap);
    if (row2_ != nullptr) {
        row2_->invalidate();
    }
}

void PlayerControlBar::updateMoreMenuForLevel() {
    if (moreMenu_ == nullptr) {
        return;
    }
    // 窄模式/迷你窗隐藏掉的功能必须仍能从「⋯」菜单到达，功能一个不丢。
    // 判据用 isHidden()：控制栏自身被隐藏时 isVisible() 恒为 false，会误判成
    // "按钮被隐藏了"从而把菜单入口全部放出来。
    const auto isButtonHidden = [](QWidget* widget) {
        return widget == nullptr || widget->isHidden();
    };
    if (menuSpeedSub_ != nullptr) {
        menuSpeedSub_->setVisible(isButtonHidden(speed_));
    }
    if (menuVolumeSub_ != nullptr) {
        menuVolumeSub_->setVisible(isButtonHidden(volume_));
    }
    if (menuResolution_ != nullptr) {
        menuResolution_->setVisible(isButtonHidden(resolution_));
    }
    if (menuPip_ != nullptr) {
        menuPip_->setVisible(isButtonHidden(pip_));
    }
    if (menuPlaylist_ != nullptr) {
        menuPlaylist_->setVisible(isButtonHidden(playlist_));
    }
}

void PlayerControlBar::applyResponsiveLayout() {
    if (row2_ == nullptr || applyingLayout_) {
        return;
    }
    const int available = availableWidth_ > 0 ? availableWidth_ : width();
    if (available <= 0) {
        // 布局尚未给出宽度（构造期/未显示）：先按完整布局摆，等 resize 再校正。
        return;
    }
    applyingLayout_ = true;

    // 找到「能放下的最完整级别」；全部隐藏都放不下时启用压缩尺寸。
    int level = kTightLevel;
    bool tight = true;
    for (int candidate = 0; candidate <= kMaxHideLevel; ++candidate) {
        if (requiredWidthForLevel(candidate, false) <= available) {
            level = candidate;
            tight = false;
            break;
        }
    }

    const bool levelChanged = (level != narrowLevel_) || (tight != tightSizes_) ||
                              (compact_ != compactApplied_);
    narrowLevel_ = level;
    tightSizes_ = tight;
    compactApplied_ = compact_;

    if (levelChanged) {
        applyButtonSizes(tight);
    }

    // 可见性：窄模式级别与迷你窗（compact）清单叠加，取交集。
    // 音量滑条例外：迷你窗保留它（宽度走 kCompactVolumeWidth），
    // 只受窄模式级别约束，不受 compact_ 约束。
    const bool showVolume = level < 1;
    const bool showBadge = !compact_ && level < 2;
    const bool showPip = level < 3;
    const bool showSpeed = !compact_ && level < 4;
    const bool showPlaylist = !compact_ && level < 5;
    const bool showFrameKeys = !compact_;

    // 只在真的变化时才动 setVisible：每次调用都会让布局重新请求尺寸。
    // 用 isHidden() 而不是 isVisible()：控制栏自身被隐藏（迷你窗自动收起）时
    // isVisible() 恒为 false，会导致每轮都重复 setVisible。
    const auto setVisibleIfChanged = [](QWidget* widget, bool visible) {
        if (widget != nullptr && widget->isHidden() == visible) {
            widget->setVisible(visible);
        }
    };
    if (volume_ != nullptr) {
        setVisibleIfChanged(volume_, showVolume);
        volume_->setFixedWidth(compact_ ? kCompactVolumeWidth : kNormalVolumeWidth);
    }
    setVisibleIfChanged(resolution_, showBadge);
    setVisibleIfChanged(pip_, showPip);
    setVisibleIfChanged(speed_, showSpeed);
    setVisibleIfChanged(playlist_, showPlaylist);
    // 迷你窗固定隐藏：快退/快进/上一个/下一个/停止/全屏。
    // 「⋯」更多键任何宽度都保留（窄模式下被隐藏的功能全靠它补齐）。
    QToolButton* const frameKeys[] = {prevFrame_, nextFrame_, prevItem_, nextItem_,
                                      stop_,     fullscreen_};
    for (QToolButton* button : frameKeys) {
        setVisibleIfChanged(button, showFrameKeys);
    }
    setVisibleIfChanged(more_, true);
    updateMoreMenuForLevel();
    if (seek_ != nullptr) {
        seek_->update();
    }
    applyingLayout_ = false;
    update();
}

void PlayerControlBar::setCompactMode(bool on) {
    if (compact_ == on) {
        return;
    }
    compact_ = on;
    // 迷你窗只有 360px 宽：保留进度条、播放/暂停、静音、音量、画中画与「⋯」。
    // 0.7.0 起「⋯」在迷你窗里也保留 —— 逐帧步进与截图/抽帧都收在里面，
    // 隐藏它等于这些功能在迷你窗里彻底消失。
    // 其余（快退/快进/上一个/下一个/停止/倍速/分辨率徽标/全屏/列表）隐藏，
    // 否则右侧按钮组会挤在一起互相覆盖。
    applyResponsiveLayout();
}

void PlayerControlBar::setAvailableWidth(int width) {
    if (availableWidth_ == width) {
        return;
    }
    availableWidth_ = width;
    applyResponsiveLayout();
}

void PlayerControlBar::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    // 控制栏自身宽度变化（窗口缩放 / splitter 拖动 / 侧栏显隐）时重新分级，
    // 不依赖 MainWindow 逐处补调用。
    applyResponsiveLayout();
}

void PlayerControlBar::updatePosition(double positionSec, double durationSec) {
    if (seek_ == nullptr) {
        return;
    }
    // 打开新文件时 MainWindow 先把时长清零再拉时长：有正时长即「已载入媒体」。
    // 只在这一条既有时钟更新链路里改 mediaLoaded_，不额外引入定时器。
    const bool loaded = durationSec > 0.0;
    if (loaded != mediaLoaded_) {
        mediaLoaded_ = loaded;
        refreshStopEnabled();
    }
    seek_->setDuration(durationSec);
    seek_->setPosition(positionSec);
    if (timeCurrent_ != nullptr) {
        timeCurrent_->setText(formatSeconds(positionSec));
    }
    if (timeTotal_ != nullptr) {
        timeTotal_->setText(formatSeconds(durationSec));
    }
}

void PlayerControlBar::paintEvent(QPaintEvent* event) {
    QWidget::paintEvent(event);
    // 控制栏顶边 1px 分隔线（QSS 无法在自定义 widget 上稳定画顶边）。
    QPainter painter(this);
    painter.setPen(Theme::tokens().divider);
    painter.drawLine(0, 0, width(), 0);
}

}  // namespace xc::ui
