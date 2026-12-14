#include "xinchuang/ui/MainWindow.hpp"

#include <QApplication>
#include <QCursor>
#include <QDateTime>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPoint>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QShowEvent>
#include <QSize>
#include <QSplitter>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QLayout>
#include <QVBoxLayout>
#include <QWidget>
#include <Qt>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <utility>

#include "xinchuang/core/Types.hpp"  // Result<void> 完整定义（PlaybackController 接口返回）。
#include "xinchuang/core/LrcParser.hpp"
#include "xinchuang/core/MediaTypes.hpp"
#include "xinchuang/app/PlaybackController.hpp"
#include "xinchuang/frame/FrameExtractor.hpp"
#include "xinchuang/ui/DirectoryBrowserWidget.hpp"
#include "xinchuang/ui/LyricsWidget.hpp"
#include "xinchuang/ui/PlayerControlBar.hpp"
#include "xinchuang/ui/PlaylistWidget.hpp"
#include "xinchuang/ui/SidePanel.hpp"
#include "xinchuang/ui/Theme.hpp"
#include "xinchuang/ui/TitleBar.hpp"
#include "xinchuang/ui/VideoSurface.hpp"

namespace xc::ui {
namespace {

// 全屏时鼠标移到屏幕底边多少像素内显示控制条。
constexpr int kFullscreenBottomZone = 90;
// 控制条自动隐藏延时（毫秒）。
constexpr int kControlBarHideMs = 2600;
// 控制条时间刷新间隔（毫秒）：UI 线程定时拉取，保证时间与总时长稳定刷新。
constexpr int kPositionPollMs = 150;
// 抽帧输出目录的环境变量覆盖名（默认落到用户图片目录 HQvPlayer/frames）。
const char* kFrameOutputEnv = "XC_FRAME_DIR";
// 逐帧步进的兜底帧率（内核报不出 container-fps 时）。
constexpr double kFallbackFps = 25.0;
// 0.7.0：控制栏外侧一对键的快退 / 快进步长（秒）。
constexpr double kSeekStepSec = 10.0;

// toast 里用的时间格式（mm:ss / hh:mm:ss），与控制栏的显示口径保持一致。
QString formatClock(double seconds) {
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

}  // namespace

MainWindow::MainWindow(
    std::unique_ptr<xc::app::PlaybackController> controller, QWidget* parent)
    : FramelessWindow(parent), controller_(std::move(controller)) {
    // 窗口级拖放：见 dragEnterEvent 的说明。
    setAcceptDrops(true);

    buildUi();
    wireCallbacks();

    if (controller_ != nullptr) {
        // 只有显式要求 mpv 自己出画（HQV_VIDEO_BACKEND=mpv）时才向播放内核交出
        // 原生窗口句柄。默认软件渲染后端用 vo=null + QPainter 光栅，不需要 wid；
        // 而 winId() 会强制 Qt 把整条祖先链都实例化成原生窗口（ukui 多后端下
        // 代价高，且会提前拉起平台侧资源），因此这里延迟到真正需要时再取。
        const char* backendMode = std::getenv("HQV_VIDEO_BACKEND");
        const bool needsNativeWindow =
            backendMode != nullptr && std::strcmp(backendMode, "mpv") == 0;
        std::uintptr_t nativeHandle = 1;  // 软件后端占位：mpv 侧不读取 wid
        if (needsNativeWindow && surface_ != nullptr) {
            nativeHandle = surface_->windowHandleValue();
        }
        controller_->attachVideoWindow(reinterpret_cast<void*>(nativeHandle));
    }

    // ---- 软件渲染后端接线（0.5.0）----
    // 容器内没有可用 GL/EGL，mpv 只做音频 + 时钟，画面由 VideoSurface 用
    // 随包 ffmpeg 解码 + QPainter 光栅绘制。这里注入路径、尺寸、帧率与主时钟。
    if (surface_ != nullptr) {
        if (controller_ != nullptr) {
            surface_->setFfmpegPath(controller_->ffmpegPath());
        }
        surface_->setDimsProvider([this]() -> QSize {
            if (controller_ == nullptr) {
                return QSize();
            }
            return QSize(controller_->videoWidth(), controller_->videoHeight());
        });
        surface_->setFpsProvider([this]() -> double {
            return controller_ == nullptr ? 0.0 : controller_->containerFps();
        });
        surface_->setClockProvider([this]() -> double {
            // 负值表示"暂不可用"，由 VideoSurface 回退墙钟。
            return controller_ == nullptr ? -1.0 : controller_->positionSec();
        });
    }

    // UI 更新定时器：UI 线程每 150ms 消费一次跨线程信箱，并主动向播放内核
    // 拉取当前位置/时长。不依赖工作线程的跨线程投递（Qt 5.9 对 std::thread
    // 的 QTimer 投递会失败，导致时间永远停在 00:00）。
    positionTimer_ = new QTimer(this);
    positionTimer_->setInterval(kPositionPollMs);
    connect(positionTimer_, &QTimer::timeout, this,
            [this]() { flushPendingUiUpdates(); });
    positionTimer_->start();

    setWindowTitle(QString::fromUtf8("HQvPlayer"));
    resize(1180, 680);
    QTimer::singleShot(0, this, [this]() { updateCenterOpenButton(); });
    scheduleCenterOpenButtonReposition();

    // 安装完成后首次启动询问是否设为默认播放器（延迟到事件循环，避免阻塞首帧）。
    QTimer::singleShot(0, this, [this]() { maybeAskDefaultPlayer(); });
}

MainWindow::~MainWindow() {
    // 显式停掉全部 QTimer 并结束解码子进程，保证退出路径干净：
    // 缺失这步时日志里会出现 "QObject::~QObject: Timers cannot be stopped
    // from another thread"（工作线程仍在投递/销毁定时器对象）。
    if (controlBarHideTimer_ != nullptr) {
        controlBarHideTimer_->stop();
    }
    if (fullscreenMouseTimer_ != nullptr) {
        fullscreenMouseTimer_->stop();
    }
    if (positionTimer_ != nullptr) {
        positionTimer_->stop();
    }
    if (surface_ != nullptr) {
        surface_->clearMedia();
    }
}

// ===================== 装配 =====================

void MainWindow::buildUi() {
    const ThemeTokens& tokens = Theme::tokens();

    centralWidget_ = new QWidget(this);
    centralWidget_->setObjectName(QStringLiteral("centralWidget"));
    setCentralWidget(centralWidget_);
    auto* rootLayout = new QVBoxLayout(centralWidget_);
    // 1px 内描边由 FramelessWindow::paintEvent 绘制，这里留出 1px 让它可见。
    rootLayout->setContentsMargins(1, 1, 1, 1);
    rootLayout->setSpacing(0);
    titleBar_ = new TitleBar(centralWidget_);
    titleBar_->setTitle(QString::fromUtf8("HQvPlayer"));
    rootLayout->addWidget(titleBar_);

    splitter_ = new QSplitter(Qt::Horizontal, centralWidget_);
    splitter_->setObjectName(QStringLiteral("bodySplitter"));
    splitter_->setHandleWidth(10);
    splitter_->setChildrenCollapsible(false);
    splitter_->setFrameShape(QFrame::NoFrame);

    // ---- 左列：视频舞台 + 控制条 ----
    leftColumn_ = new QWidget(splitter_);
    auto* leftLayout = new QVBoxLayout(leftColumn_);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(0);

    stage_ = new QWidget(leftColumn_);
    stage_->setObjectName(QStringLiteral("videoStage"));
    auto* stageLayout = new QVBoxLayout(stage_);
    stageLayout->setContentsMargins(0, 0, 0, 0);
    stageLayout->setSpacing(0);
    surface_ = new VideoSurface(stage_);
    // objectName 供拖放自测探针（tests/qt/dnd_probe.cpp）定位控件做断言与留证，
    // 不参与任何样式选择器。
    surface_->setObjectName(QStringLiteral("videoSurface"));
    stageLayout->addWidget(surface_, 1);

    // 0.7.0：中央大按钮与歌词层改为 **surface_ 的子控件**（不进入布局）。
    // 0.6.x 之前它们是 stage_ 的子控件，靠手工按 surface_->geometry() 居中；
    // splitter 的尺寸在 resizeEvent/showEvent 之后才定稿，按钮按旧宽度定位后
    // 不再更新，窗口一缩小按钮就明显偏到窗口中部（用户反馈「打开媒体文件也偏了」）。
    // 做成视频区自己的子控件后，坐标系与 surface_ 的 rect 完全一致，
    // 只需在 surface_ 的 Resize 事件里重算即可严格居中。
    centerOpenButton_ = new QPushButton(QString::fromUtf8("+  打开媒体文件"), surface_);
    centerOpenButton_->setObjectName(QStringLiteral("centerOpenButton"));
    centerOpenButton_->setToolTip(QString::fromUtf8("打开本地视频或音频文件"));
    centerOpenButton_->setCursor(Qt::PointingHandCursor);
    centerOpenButton_->setFocusPolicy(Qt::NoFocus);
    centerOpenButton_->setProperty("xcNoDrag", true);
    centerOpenButton_->raise();

    // 歌词层同样挂在视频区上，由 positionCenterOpenButton 定位。
    lyricsWidget_ = new LyricsWidget(surface_);
    controlBar_ = new PlayerControlBar(leftColumn_);
    leftLayout->addWidget(stage_, 1);
    leftLayout->addWidget(controlBar_, 0);

    // ---- 右侧栏：圆角卡片 + 播放列表 / 文件浏览 ----
    sidePanel_ = new SidePanel(splitter_);
    playlistWidget_ = new PlaylistWidget(sidePanel_);
    playlistWidget_->setObjectName(QStringLiteral("playlistWidget"));
    directoryBrowser_ = new DirectoryBrowserWidget(sidePanel_);
    sidePanel_->setPlaylistWidget(playlistWidget_);
    sidePanel_->setBrowserWidget(directoryBrowser_);
    sidePanel_->setView(SidePanel::View::Playlist);

    splitter_->addWidget(leftColumn_);
    splitter_->addWidget(sidePanel_);
    splitter_->setStretchFactor(0, 1);
    splitter_->setStretchFactor(1, 0);
    splitter_->setSizes({858, tokens.sidePanelWidth});
    rootLayout->addWidget(splitter_, 1);
    // 侧栏宽度记忆（设计稿允许拖拽，且记忆到 QSettings）。
    QSettings settings(QStringLiteral("hqvplayer"), QStringLiteral("hqvplayer"));
    const int savedPanelWidth = settings.value(QStringLiteral("ui/sidePanelWidth"), 0).toInt();
    if (savedPanelWidth >= 240 && savedPanelWidth <= 640) {
        splitter_->setSizes({std::max(400, 1180 - 10 - savedPanelWidth), savedPanelWidth});
    }
    connect(splitter_, &QSplitter::splitterMoved, this, [this](int, int) {
        const QList<int> sizes = splitter_->sizes();
        if (sizes.size() >= 2) {
            QSettings store(QStringLiteral("hqvplayer"), QStringLiteral("hqvplayer"));
            store.setValue(QStringLiteral("ui/sidePanelWidth"), sizes.at(1));
        }
        // splitter 拖动会改变视频区宽度：立刻 + 延迟各补一次居中。
        positionCenterOpenButton();
        scheduleCenterOpenButtonReposition();
    });
    setTitleBar(titleBar_);

    // ---- 全屏控制条自动隐藏 ----
    controlBarHideTimer_ = new QTimer(this);
    controlBarHideTimer_->setSingleShot(true);
    connect(controlBarHideTimer_, &QTimer::timeout, this, [this]() {
        if (controlBar_ == nullptr) {
            return;
        }
        if (isFullScreen()) {
            // 鼠标仍停留在底边时不要隐藏，否则会出现"唤出后马上消失"。
            const QPoint local = mapFromGlobal(QCursor::pos());
            if (local.y() >= height() - kFullscreenBottomZone) {
                controlBarHideTimer_->start(kControlBarHideMs);
                return;
            }
            controlBar_->hide();
            return;
        }
        if (miniMode_) {
            const QPoint local = mapFromGlobal(QCursor::pos());
            if (rect().contains(local) &&
                local.y() >= height() - controlBar_->height()) {
                controlBarHideTimer_->start(kControlBarHideMs);
                return;
            }
            controlBar_->hide();
        }
    });

    // mpv 使用原生 X11 子窗口，可能吞掉 Qt 的 MouseMove 事件。
    // 用定时器主动轮询鼠标位置，保证全屏/迷你窗下控制条始终能靠鼠标唤出。
    fullscreenMouseTimer_ = new QTimer(this);
    fullscreenMouseTimer_->setInterval(150);
    connect(fullscreenMouseTimer_, &QTimer::timeout, this, [this]() {
        if (controlBar_ == nullptr) {
            return;
        }
        const QPoint local = mapFromGlobal(QCursor::pos());
        if (isFullScreen()) {
            if (local.y() >= height() - kFullscreenBottomZone) {
                if (!controlBar_->isVisible()) {
                    controlBar_->show();
                    controlBar_->raise();
                }
                controlBarHideTimer_->start(kControlBarHideMs);
            }
            return;
        }
        if (miniMode_) {
            // 迷你窗：鼠标进入窗口即悬停显示控制条，移出窗口立刻收起（B13）。
            if (rect().contains(local)) {
                if (!controlBar_->isVisible()) {
                    controlBar_->show();
                    controlBar_->raise();
                }
                controlBarHideTimer_->start(kControlBarHideMs);
            } else if (controlBar_->isVisible()) {
                controlBar_->hide();
            }
        }
    });

    // 子控件统一开启鼠标跟踪：qApp 级事件过滤器靠 MouseMove 更新边缘光标。
    surface_->setMouseTracking(true);
    centralWidget_->setMouseTracking(true);
}

void MainWindow::wireCallbacks() {
    if (controller_ != nullptr) {
        xc::app::PlaybackCallbacks callbacks;
        callbacks.onStatus = [this](const std::string& text) { onStatus(text); };
        callbacks.onPosition = [this](double position) { onPosition(position); };
        callbacks.onDuration = [this](double duration) { onDuration(duration); };
        callbacks.onPlaybackEnded = [this]() { onPlaybackEnded(); };
        callbacks.onVideoSource = [this](const std::string& path, double position) {
            onVideoSource(path, position);
        };
        controller_->setCallbacks(callbacks);
    }

    connect(centerOpenButton_, &QPushButton::clicked, this,
            [this]() { openFilesDialog(); });

    // ---- 标题栏 ----
    connect(titleBar_, &TitleBar::minimizeRequested, this, [this]() { showMinimized(); });
    connect(titleBar_, &TitleBar::maximizeRequested, this, [this]() { toggleMaximize(); });
    connect(titleBar_, &TitleBar::closeRequested, this, [this]() { close(); });
    connect(titleBar_, &TitleBar::dragRequested, this,
            [this](const QPoint& globalPos) { beginTitleDrag(globalPos); });
    connect(this, &FramelessWindow::maximizeChanged, this, [this](bool maximized) {
        titleBar_->setMaximizedState(maximized);
    });
    connect(this, &FramelessWindow::miniModeChanged, this,
            [this](bool on) { applyMiniModeLayout(on); });

    // ---- 侧栏 ----
    connect(sidePanel_, &SidePanel::addFileRequested, this,
            [this]() { openFilesDialog(); });
    // 0.7.0：侧栏头部「删除所选」按钮 → 走播放列表统一的删除路径，
    // 删除结果再由 setItemsRemovedCallback 回到这里（停播 / 刷新中央按钮）。
    connect(sidePanel_, &SidePanel::removeSelectedRequested, this, [this]() {
        if (playlistWidget_ != nullptr) {
            playlistWidget_->removeSelected();
        }
    });

    // ---- 播放列表 / 文件浏览 ----
    playlistWidget_->setActivateCallback(
        [this](const QString& path) { activateFile(path); });
    playlistWidget_->setFilesDroppedCallback([this](const QStringList& paths) {
        // 拖到播放列表也走主窗口统一落点：过滤/展开目录/去重/入列/播第一个。
        // 这样"拖到列表"与"拖到画面区"不会各自演化成两套行为。
        return handleDroppedPaths(paths);
    });
    // 0.7.0：删除通知。列表自己不知道"正在播哪一条"，由主窗口决定是否停播。
    playlistWidget_->setItemsRemovedCallback(
        [this](const QStringList& removed) { handlePlaylistItemsRemoved(removed); });
    directoryBrowser_->setFileActivatedCallback(
        [this](const QString& path) { activateFile(path); });
    directoryBrowser_->setFilesAddedCallback([this](const QStringList& paths) {
        playlistWidget_->addFiles(paths);
    });

    wireControlBar();
}

void MainWindow::wireControlBar() {
    PlayerControlBar::Callbacks callbacks;

    // 0.7.0：外侧一对键改为快退 / 快进；逐帧步进移到「⋯」菜单，
    // 但仍走同一份 stepFrame(±1) 实现，功能没有丢。
    callbacks.onPrevFrame = [this]() { stepFrame(-1); };
    callbacks.onNextFrame = [this]() { stepFrame(1); };
    callbacks.onRewind = [this]() { seekBySeconds(-kSeekStepSec); };
    callbacks.onForward = [this]() { seekBySeconds(kSeekStepSec); };
    callbacks.onTogglePlayPause = [this]() {
        if (controller_ == nullptr || currentMediaPath_.isEmpty()) {
            notify(QString::fromUtf8("请先打开媒体文件"));
            return;
        }
        if (playing_) {
            controller_->pause();
            setPlaying(false);
        } else {
            controller_->play();
            setPlaying(true);
        }
    };
    callbacks.onPrevItem = [this]() { playPrevItem(); };
    callbacks.onNextItem = [this]() { playNextItem(); };

    callbacks.onSeek = [this](double seconds) {
        if (controller_ != nullptr) {
            controller_->seek(seconds);
        }
        // 软件后端：seek 需要同时重启解码子进程（-ss 定位），
        // 重启期间保留最后一帧避免黑屏闪烁。
        if (surface_ != nullptr) {
            surface_->seekTo(seconds);
        }
        positionSec_ = seconds;
        updateControlBar();
    };
    callbacks.onSeekBy = [this](double delta) {
        if (controller_ == nullptr) {
            return;
        }
        double target = controller_->positionSec() + delta;
        target = std::max(0.0, target);
        if (durationSec_ > 0.0) {
            target = std::min(target, durationSec_);
        }
        controller_->seek(target);
        if (surface_ != nullptr) {
            surface_->seekTo(target);
        }
        positionSec_ = target;
        updateControlBar();
    };
    callbacks.onVolume = [this](int volume) {
        if (controller_ != nullptr) {
            controller_->setVolume(volume);
        }
        if (controlBar_ != nullptr) {
            controlBar_->setMutedState(volume <= 0);
        }
    };
    callbacks.onMute = [this]() {
        if (controller_ == nullptr) {
            return;
        }
        muted_ = !muted_;
        controller_->setVolume(muted_ ? 0 : 100);
        controlBar_->setVolumeValue(muted_ ? 0 : 100);
        controlBar_->setMutedState(muted_);
        notify(muted_ ? QString::fromUtf8("已静音") : QString::fromUtf8("已取消静音"));
    };
    callbacks.onSpeed = [this](double speed) {
        if (controller_ != nullptr) {
            controller_->setSpeed(speed);
        }
        // 倍速同时作用于墙钟与解码节流（帧仍按时间戳取，天然跟随）。
        if (surface_ != nullptr) {
            surface_->setSpeed(speed);
        }
        notify(QString::fromUtf8("播放倍速：%1x").arg(speed));
    };
    callbacks.onFullscreen = [this]() {
        // 进入时隐藏标题栏/侧栏，控制条短暂显示后自动隐藏，鼠标移到屏幕底边可随时唤出。
        if (isFullScreen()) {
            showNormal();
            fullscreenMouseTimer_->stop();
            controlBarHideTimer_->stop();
            controlBar_->setFullscreenState(false);
            titleBar_->show();
            controlBar_->show();
            controlBar_->raise();
            sidePanel_->setVisible(listVisible_);
            setCornerRadius(Theme::tokens().windowRadius);
            // 退出全屏后中央按钮要重新可见：updateCenterOpenButton 负责可见性，
            // 内部会顺带定位；再补两次延迟校正覆盖 splitter 重新定稿。
            updateCenterOpenButton();
            scheduleCenterOpenButtonReposition();
        } else {
            showFullScreen();
            controlBar_->setFullscreenState(true);
            titleBar_->hide();
            sidePanel_->hide();
            controlBar_->show();
            controlBar_->raise();
            fullscreenMouseTimer_->start();
            controlBarHideTimer_->start(kControlBarHideMs);
            updateCenterOpenButton();
            scheduleCenterOpenButtonReposition();
        }
    };
    callbacks.onTogglePlaylist = [this]() { toggleRightList(); };
    callbacks.onPip = [this]() { toggleMiniMode(); };
    callbacks.onResolutionInfo = [this]() {
        if (controller_ == nullptr || currentMediaPath_.isEmpty()) {
            notify(QString::fromUtf8("尚未打开媒体文件"));
            return;
        }
        const int width = controller_->videoWidth();
        const int height = controller_->videoHeight();
        const double fps = controller_->containerFps();
        if (width <= 0 || height <= 0) {
            notify(QString::fromUtf8("当前媒体无视频画面（纯音频）"));
            return;
        }
        notify(QString::fromUtf8("%1×%2 @ %3 fps")
                   .arg(width)
                   .arg(height)
                   .arg(fps > 0.0 ? fps : kFallbackFps, 0, 'f', 2));
    };
    callbacks.onStop = [this]() { stopPlayback(); };
    callbacks.onSnapshot = [this]() { takeSnapshot(); };
    callbacks.onBatch = [this]() { batchExtract(); };

    controlBar_->setCallbacks(callbacks);
    controlBar_->setPlayingState(false);
    controlBar_->setFullscreenState(false);
    controlBar_->setPlaylistVisibleState(true);
    controlBar_->setPipState(false);
    controlBar_->setSpeedLabel(1.0);
    controlBar_->setVolumeValue(100);
    controlBar_->setResolutionText(QStringLiteral("--"));
    resolutionText_ = QStringLiteral("--");
}

// ===================== 事件 =====================

void MainWindow::resizeEvent(QResizeEvent* event) {
    FramelessWindow::resizeEvent(event);
    // 布局在事件回调之后才激活，延迟一帧读取 surface 的真实几何。
    positionCenterOpenButton();
    scheduleCenterOpenButtonReposition();
}

void MainWindow::showEvent(QShowEvent* event) {
    FramelessWindow::showEvent(event);
    // 首次显示时 splitter 才真正布局完成，延迟定位中央按钮。
    positionCenterOpenButton();
    scheduleCenterOpenButtonReposition();
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    // 先交给 FramelessWindow：拖动、8 向缩放、边缘光标（qApp 级过滤器）。
    if (FramelessWindow::eventFilter(watched, event)) {
        return true;
    }
    if (event == nullptr) {
        return false;
    }
    const QEvent::Type type = event->type();

    // ---- 窗口级拖放拦截 ----
    // ukui 平台主题会给每个控件单独的原生 X 窗口：真实拖放的 XdndEnter 发给
    // "光标下的那个 X 窗口"。在主窗口整棵子控件树上统一截获后转发给主窗口的
    // 同一套处理逻辑，保证视频区 / 控制条 / 侧栏三个落点行为完全一致。
    if (type == QEvent::DragEnter || type == QEvent::DragMove ||
        type == QEvent::DragLeave || type == QEvent::Drop) {
        auto* widget = qobject_cast<QWidget*>(watched);
        const bool insideWindow =
            (watched == this) || (widget != nullptr && widget->window() == this);
        if (insideWindow) {
            switch (type) {
                case QEvent::DragEnter:
                    dragEnterEvent(static_cast<QDragEnterEvent*>(event));
                    return true;
                case QEvent::DragMove:
                    dragMoveEvent(static_cast<QDragMoveEvent*>(event));
                    return true;
                case QEvent::DragLeave:
                    dragLeaveEvent(static_cast<QDragLeaveEvent*>(event));
                    return true;
                case QEvent::Drop:
                    dropEvent(static_cast<QDropEvent*>(event));
                    return true;
                default:
                    break;
            }
        }
    }

    // 视频区尺寸变化（splitter 拖动 / 进出全屏 / 侧栏显隐）后重新居中按钮。
    // 0.7.0 起按钮是 surface_ 的子控件，这里的几何就是它的父坐标系，
    // 因此可以立刻定位，再补两次延迟校正覆盖"布局尚未定稿"的情况。
    if (watched == surface_ && type == QEvent::Resize) {
        positionCenterOpenButton();
        scheduleCenterOpenButtonReposition();
    }
    // 顶层布局重排请求（侧栏显隐、迷你窗进出都会触发）同样补一次。
    if (type == QEvent::LayoutRequest) {
        auto* widget = qobject_cast<QWidget*>(watched);
        if (widget != nullptr && widget->window() == this) {
            scheduleCenterOpenButtonReposition();
        }
    }

    // 迷你窗口：鼠标进入窗口即显示控制条，离开一段时间后自动隐藏。
    if (miniMode_ && type == QEvent::MouseMove) {
        auto* widget = qobject_cast<QWidget*>(watched);
        if (widget != nullptr && widget->window() == this) {
            if (!controlBar_->isVisible()) {
                controlBar_->show();
                controlBar_->raise();
            }
            controlBarHideTimer_->start(kControlBarHideMs);
        }
    }

    // 全屏：鼠标贴底边唤出控制条（定时器轮询之外的即时响应）。
    if (type == QEvent::MouseMove && isFullScreen()) {
        auto* mouseEvent = static_cast<QMouseEvent*>(event);
        const QPoint local = mapFromGlobal(mouseEvent->globalPos());
        if (local.y() >= height() - kFullscreenBottomZone) {
            if (!controlBar_->isVisible()) {
                controlBar_->show();
                controlBar_->raise();
            }
            controlBarHideTimer_->start(kControlBarHideMs);
        }
    }
    return false;
}

// ===================== 窗口级拖放（0.5.2） =====================
//
// 数据流（与"双击 / 命令行传参打开"共用同一条链路）：
//   XdndEnter/DragEnter → dragEnterEvent（分类 + 显示提示）
//   XdndPosition/DragMove → dragMoveEvent（保持提示，仅内容变化时重绘）
//   离开 / 放下 → dragLeaveEvent / dropEvent → handleDroppedPaths
//   handleDroppedPaths → 过滤(isMediaFile) + 目录展开 + 去重
//                      → playlistWidget_->addFiles(全部)
//                      → playMedia(第一个) → controller_->openFile/openAudioFile
//                        （.dav 在 openFile 内部按 isDahuaDav() 分流到 DAV 转封装）
//
// 线程约束：拖放事件只在 UI 线程到达，所以这些函数里可以安全地操作控件；
// 反之，它们绝不直接跨线程调用播放内核的回调（回调只写信箱）。

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
    const DropPayload payload = inspectDropMime(event->mimeData());
    // 拖放问题排查的关键一行：能确认 X11 的 XdndEnter 是否真的走到了主窗口。
    std::cerr << "[ui] 拖放进入：可播放 " << payload.media.size()
              << " 个（非本地 " << payload.nonLocalCount << "，不支持 "
              << payload.unsupportedCount << "，目录 " << payload.dirCount << "）"
              << std::endl;
    updateDropHint(payload);
    // 即使当前内容不可播放也先接受：drop 事件只会发给接受拖放的控件，
    // 只有在 dropEvent 里才有机会把"为什么没播"写进提示。
    event->setDropAction(Qt::CopyAction);
    event->accept();
}

void MainWindow::dragMoveEvent(QDragMoveEvent* event) {
    // 与 dragEnter 保持一致：持续接受才能持续收到后续的位置/放下事件。
    const DropPayload payload = inspectDropMime(event->mimeData());
    updateDropHint(payload);
    event->setDropAction(Qt::CopyAction);
    event->accept();
}

void MainWindow::dragLeaveEvent(QDragLeaveEvent* event) {
    // 拖出窗口（或按 Esc 取消）时立刻撤掉提示层。
    clearDropHint();
    FramelessWindow::dragLeaveEvent(event);
}

void MainWindow::dropEvent(QDropEvent* event) {
    clearDropHint();
    const QMimeData* mime = event->mimeData();
    if (mime == nullptr || !mime->hasUrls()) {
        FramelessWindow::dropEvent(event);
        return;
    }
    // 只处理本地文件 URL；http/ftp 等不下载，交给 handleDroppedPaths 提示。
    QStringList localPaths;
    int remoteCount = 0;
    const QList<QUrl> urls = mime->urls();
    for (const QUrl& url : urls) {
        if (!url.isLocalFile()) {
            ++remoteCount;
            continue;
        }
        const QString path = url.toLocalFile();
        if (path.isEmpty()) {
            ++remoteCount;
            continue;
        }
        localPaths.append(path);
    }
    if (handleDroppedPaths(localPaths, remoteCount)) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
        return;
    }
    event->ignore();
}

MainWindow::DropPayload MainWindow::inspectDropMime(const QMimeData* mime) const {
    DropPayload payload;
    if (mime == nullptr || !mime->hasUrls()) {
        return payload;
    }
    QStringList localPaths;
    const QList<QUrl> urls = mime->urls();
    for (const QUrl& url : urls) {
        if (!url.isLocalFile()) {
            ++payload.nonLocalCount;
            continue;
        }
        const QString path = url.toLocalFile();
        if (path.isEmpty()) {
            ++payload.nonLocalCount;
            continue;
        }
        localPaths.append(path);
    }
    DropPayload local = inspectPaths(localPaths);
    local.nonLocalCount += payload.nonLocalCount;
    return local;
}

MainWindow::DropPayload MainWindow::inspectPaths(const QStringList& rawPaths) const {
    DropPayload payload;
    for (const QString& raw : rawPaths) {
        if (raw.isEmpty()) {
            continue;
        }
        const QFileInfo info(raw);
        if (info.isDir()) {
            // 目录：只列本层媒体文件（不递归），避免一次拖入整个录像根目录时
            // 把上万条记录塞进播放列表。
            ++payload.dirCount;
            const QDir dir(raw);
            const QStringList entries = dir.entryList(
                QDir::Files | QDir::Readable | QDir::NoDotAndDotDot, QDir::Name);
            bool anyFromDir = false;
            for (const QString& name : entries) {
                const QString candidate = dir.absoluteFilePath(name);
                if (!xc::core::isMediaFile(candidate.toStdString())) {
                    continue;
                }
                payload.media.append(candidate);
                anyFromDir = true;
            }
            if (!anyFromDir) {
                // 目录存在但没有媒体文件：计入"不支持"，由调用方给出明确提示。
                ++payload.unsupportedCount;
            }
            continue;
        }
        if (!info.exists() || !info.isFile()) {
            ++payload.unsupportedCount;
            continue;
        }
        if (!xc::core::isMediaFile(raw.toStdString())) {
            ++payload.unsupportedCount;
            continue;
        }
        payload.media.append(info.absoluteFilePath());
    }
    // 去重但保持顺序：同一次拖入里重复的文件不重复入列（列表本身也会再查一遍）。
    QStringList unique;
    for (const QString& path : payload.media) {
        if (!unique.contains(path)) {
            unique.append(path);
        }
    }
    payload.media = unique;
    return payload;
}

bool MainWindow::handleDroppedPaths(const QStringList& rawPaths, int nonLocalCount) {
    DropPayload payload = inspectPaths(rawPaths);
    payload.nonLocalCount += nonLocalCount < 0 ? 0 : nonLocalCount;
    if (payload.media.isEmpty()) {
        reportUnplayableDrop(payload);
        return false;
    }

    // 先入列（PlaylistWidget::addFiles 内部按完整路径去重，重复拖入不会膨胀），
    // 再复用 openFilesDialog / openFile 完全相同的起播路径：playMedia 内部按
    // isAudioFile 分流到 openAudioFile，其余交给 controller_->openFile，
    // .dav 的 DAV 转封装分支就在 openFile 里，这里不绕过它。
    playlistWidget_->addFiles(payload.media);
    QString status =
        QString::fromUtf8("已加入 %1 个媒体文件，正在播放：%2")
            .arg(payload.media.size())
            .arg(QFileInfo(payload.media.first()).fileName());
    if (payload.dirCount > 0) {
        status += QString::fromUtf8("（目录仅列出本层媒体文件）");
    }
    if (payload.unsupportedCount > 0) {
        status += QString::fromUtf8("；已忽略 %1 个不支持的文件")
                      .arg(payload.unsupportedCount);
    }
    if (payload.nonLocalCount > 0) {
        status += QString::fromUtf8("；已忽略 %1 个网络链接")
                      .arg(payload.nonLocalCount);
    }
    // 先上屏再起播：若打开失败，playMedia 会用自己的"打开失败：…"覆盖本条，
    // 用户看到的永远是最后、最准确的信息。
    notify(status);
    playMedia(payload.media.first());
    return true;
}

void MainWindow::updateDropHint(const DropPayload& payload) {
    if (surface_ == nullptr) {
        return;
    }
    if (payload.media.isEmpty()) {
        // 不接受的内容：直接说明原因，免得用户以为"又没反应"。
        surface_->setDropHint(
            QString::fromUtf8("此内容无法播放\n请拖入本地视频或音频文件"));
        updateCenterOpenButton();
        return;
    }
    const QString first = QFileInfo(payload.media.first()).fileName();
    QString hint = QString::fromUtf8("松开鼠标以播放：%1").arg(first);
    if (payload.media.size() > 1) {
        hint += QString::fromUtf8("\n（共 %1 个文件，按拖入顺序加入播放列表）")
                    .arg(payload.media.size());
    }
    surface_->setDropHint(hint);
    // 中央"打开媒体文件"按钮压在提示层之上会挡住文字，拖动经过期间先收起。
    updateCenterOpenButton();
}

void MainWindow::clearDropHint() {
    if (surface_ != nullptr) {
        surface_->clearDropHint();
    }
    updateCenterOpenButton();
}

void MainWindow::reportUnplayableDrop(const DropPayload& payload) {
    QString message = QString::fromUtf8("拖入的内容里没有可播放的媒体文件");
    if (payload.nonLocalCount > 0 && payload.unsupportedCount == 0 &&
        payload.dirCount == 0) {
        message = QString::fromUtf8("仅支持拖入本地媒体文件，未打开任何内容");
    } else if (payload.dirCount > 0 && payload.unsupportedCount > 0) {
        message = QString::fromUtf8("拖入的目录中没有可播放的媒体文件（仅列出本层）");
    }
    if (payload.nonLocalCount > 0) {
        message += QString::fromUtf8("；另有 %1 个非本地链接已忽略")
                       .arg(payload.nonLocalCount);
    }
    if (payload.unsupportedCount > 0 && payload.dirCount == 0) {
        message += QString::fromUtf8("；已忽略 %1 个不支持的文件")
                       .arg(payload.unsupportedCount);
    }
    notify(message);
}

// ===================== 播放状态 =====================

void MainWindow::setPlaying(bool playing) {
    playing_ = playing;
    if (controlBar_ != nullptr) {
        controlBar_->setPlayingState(playing);
    }
    // 软件渲染：暂停即停止取帧（保留当前帧），恢复即继续按主时钟取帧。
    if (surface_ != nullptr) {
        surface_->setPaused(!playing);
    }
    // 列表高亮只在真正有媒体时跟随当前文件。
    if (playing && playlistWidget_ != nullptr && !currentMediaPath_.isEmpty()) {
        playlistWidget_->setPlayingPath(currentMediaPath_);
    }
    updateCenterOpenButton();
}

void MainWindow::updateCenterOpenButton() {
    if (centerOpenButton_ == nullptr || surface_ == nullptr) {
        return;
    }
    const bool hasMedia = !currentMediaPath_.isEmpty();
    // 可见 = (!有媒体 || 暂停/结束) && 没有拖入提示 && 非全屏 && 非迷你窗
    const bool visible = (!hasMedia || !playing_) && !surface_->hasDropHint() &&
                         !isFullScreen() && !miniMode_;
    centerOpenButton_->setVisible(visible);
    surface_->setOpenButtonHintVisible(visible && !hasMedia);
    if (visible) {
        positionCenterOpenButton();
    }
}

void MainWindow::positionCenterOpenButton() {
    if (centerOpenButton_ == nullptr || surface_ == nullptr) {
        return;
    }
    // 0.7.0：按钮与歌词层都是 surface_ 的子控件，坐标系就是 surface_->rect()，
    // 不再需要"surface 在 stage 里的几何"这种间接换算 —— 那正是 0.6.x 偏移的来源。
    const QRect surfaceRect = surface_->rect();
    if (surfaceRect.width() <= 0 || surfaceRect.height() <= 0) {
        return;
    }
    const QSize buttonSize = centerOpenButton_->sizeHint();
    // 居中后 clamp 到视频区内：窗口极窄时按钮不会跑到画面外被裁掉。
    const int maxX = std::max(0, surfaceRect.width() - buttonSize.width());
    const int maxY = std::max(0, surfaceRect.height() - buttonSize.height());
    const int x = std::min(maxX, std::max(0, (surfaceRect.width() - buttonSize.width()) / 2));
    const int y = std::min(maxY, std::max(0, (surfaceRect.height() - buttonSize.height()) / 2));
    centerOpenButton_->setGeometry(x, y, buttonSize.width(), buttonSize.height());
    centerOpenButton_->raise();

    // 歌词层贴在视频区靠下位置，宽度略窄于画面，避免遮住边缘。
    if (lyricsWidget_ != nullptr && lyricsWidget_->hasLyrics()) {
        const int margin = 24;
        const int lyricsWidth = std::max(200, surfaceRect.width() - margin * 2);
        const QSize lyricsHint = lyricsWidget_->sizeHint();
        const int lyricsHeight = std::min(lyricsHint.height(), surfaceRect.height() / 2);
        const int lx = std::min(std::max(0, (surfaceRect.width() - lyricsWidth) / 2),
                                std::max(0, surfaceRect.width() - lyricsWidth));
        const int ly = std::max(0, surfaceRect.height() - lyricsHeight - 16);
        lyricsWidget_->setGeometry(lx, ly, lyricsWidth, lyricsHeight);
        lyricsWidget_->raise();
    }
}

void MainWindow::scheduleCenterOpenButtonReposition() {
    // 布局在事件回调之后才定稿：0ms 覆盖"下一轮事件循环"，50ms 覆盖
    // splitter / 侧栏显隐 / 进出全屏的收尾。两次都很便宜，不会造成可见抖动。
    QTimer::singleShot(0, this, [this]() { positionCenterOpenButton(); });
    QTimer::singleShot(50, this, [this]() { positionCenterOpenButton(); });
}

void MainWindow::toggleRightList() {
    listVisible_ = !listVisible_;
    if (!miniMode_ && !isFullScreen()) {
        sidePanel_->setVisible(listVisible_);
    }
    controlBar_->setPlaylistVisibleState(listVisible_);
    // 侧栏显隐会改变视频区宽度：立刻 + 延迟各补一次居中。
    positionCenterOpenButton();
    scheduleCenterOpenButtonReposition();
}

void MainWindow::toggleMiniMode() { setMiniMode(!isMiniMode()); }

void MainWindow::applyMiniModeLayout(bool on) {
    miniMode_ = on;
    if (titleBar_ != nullptr) {
        titleBar_->setVisible(!on);
    }
    if (sidePanel_ != nullptr) {
        sidePanel_->setVisible(!on && listVisible_ && !isFullScreen());
    }
    if (controlBar_ != nullptr) {
        if (on) {
            controlBar_->hide();
        } else {
            controlBar_->show();
            controlBar_->raise();
        }
        controlBar_->setPipState(on);
        controlBar_->setCompactMode(on);
    }
    // 迷你窗里只剩视频画面：放开顶层布局的最小尺寸约束，否则 Qt 会把
    // resize(360×202) 夹到"标题栏+控制条+侧栏"算出的最小值上。
    if (QWidget* central = centralWidget()) {
        if (QLayout* layout = central->layout()) {
            layout->setSizeConstraint(on ? QLayout::SetNoConstraint
                                        : QLayout::SetDefaultConstraint);
            layout->activate();
        }
    }
    // 迷你窗同样靠鼠标轮询唤出控制条（mpv 原生子窗口会吞掉 MouseMove）。
    if (fullscreenMouseTimer_ != nullptr) {
        if (on) {
            fullscreenMouseTimer_->start();
            controlBarHideTimer_->start(kControlBarHideMs);
        } else if (!isFullScreen()) {
            fullscreenMouseTimer_->stop();
            controlBarHideTimer_->stop();
        }
    }
    updateCenterOpenButton();
    scheduleCenterOpenButtonReposition();
    if (on) {
        notify(QString::fromUtf8("已进入迷你窗口（画中画），退出请点控制条上的画中画按钮"));
    } else {
        notify(QString::fromUtf8("已退出迷你窗口"));
    }
}

void MainWindow::stepFrame(int direction) {
    if (controller_ == nullptr || currentMediaPath_.isEmpty()) {
        notify(QString::fromUtf8("请先打开媒体文件"));
        return;
    }
    // 逐帧步进必须暂停，否则内核时钟会立刻把位置推走。
    if (playing_) {
        controller_->pause();
        setPlaying(false);
    }
    double fps = controller_->containerFps();
    if (!(fps >= 1.0 && fps <= 240.0)) {
        fps = kFallbackFps;
    }
    const double delta = static_cast<double>(direction) * (1.0 / fps);
    double target = controller_->positionSec() + delta;
    target = std::max(0.0, target);
    if (durationSec_ > 0.0) {
        target = std::min(target, durationSec_);
    }
    controller_->seek(target);
    if (surface_ != nullptr) {
        surface_->seekTo(target);
    }
    positionSec_ = target;
    updateControlBar();
    notify(QString::fromUtf8("%1一帧（≈%2 ms，按 %3 fps 换算）")
               .arg(direction < 0 ? QString::fromUtf8("后退")
                                  : QString::fromUtf8("前进"))
               .arg(static_cast<int>(std::lround(1000.0 / fps)))
               .arg(fps, 0, 'f', 2));
}

void MainWindow::seekBySeconds(double delta) {
    if (controller_ == nullptr || currentMediaPath_.isEmpty()) {
        notify(QString::fromUtf8("请先打开媒体文件"));
        return;
    }
    double target = controller_->positionSec() + delta;
    target = std::max(0.0, target);
    if (durationSec_ > 0.0) {
        target = std::min(target, durationSec_);
    }
    controller_->seek(target);
    // 软件后端：相对 seek 同样要重启解码子进程（-ss 定位）。
    if (surface_ != nullptr) {
        surface_->seekTo(target);
    }
    positionSec_ = target;
    updateControlBar();
    notify(QString::fromUtf8("%1 %2 秒 → %3")
               .arg(delta < 0.0 ? QString::fromUtf8("快退") : QString::fromUtf8("快进"))
               .arg(static_cast<int>(std::lround(std::fabs(delta))))
               .arg(formatClock(target)));
}

void MainWindow::handlePlaylistItemsRemoved(const QStringList& removedPaths) {
    if (removedPaths.isEmpty()) {
        return;
    }
    // 删掉的是不是"正在播放的条目"只有主窗口知道；列表自己只负责把路径报上来。
    if (!currentMediaPath_.isEmpty() && removedPaths.contains(currentMediaPath_)) {
        // 走既有停止路径：内核停播 + 清空画面 + 进度归零 + 列表高亮清空。
        stopPlayback();
        // stopPlayback 不清当前媒体（"停止"允许再次点播放），但条目已经从列表里消失，
        // 必须把当前媒体一并清掉，否则控制栏/中央按钮会以为还有媒体可播。
        currentMediaPath_.clear();
        positionSec_ = 0.0;
        durationSec_ = 0.0;
        {
            std::lock_guard<std::mutex> lock(uiStateMutex_);
            pendingPositionSec_ = 0.0;
            pendingDurationSec_ = 0.0;
            pendingPositionValid_ = false;
            pendingDurationValid_ = false;
            pendingPlaybackEnded_ = false;
        }
        if (lyricsWidget_ != nullptr) {
            lyricsWidget_->clearLyrics();
        }
        updateControlBar();
        updateResolutionBadge();
        notify(QString::fromUtf8("已从播放列表移除正在播放的条目"));
    }
    updateCenterOpenButton();
}

void MainWindow::playPrevItem() {
    if (playlistWidget_ == nullptr || playlistWidget_->count() == 0) {
        return;
    }
    if (!playlistWidget_->selectPrev()) {
        notify(QString::fromUtf8("已经是第一个条目"));
        return;
    }
    const QString path = playlistWidget_->pathOfItem(playlistWidget_->currentRow());
    if (!path.isEmpty()) {
        playMedia(path);
    }
}

void MainWindow::playNextItem() {
    if (playlistWidget_ == nullptr || playlistWidget_->count() == 0) {
        return;
    }
    if (!playlistWidget_->selectNext()) {
        notify(QString::fromUtf8("已经是最后一个条目"));
        return;
    }
    const QString path = playlistWidget_->pathOfItem(playlistWidget_->currentRow());
    if (!path.isEmpty()) {
        playMedia(path);
    }
}

void MainWindow::updateResolutionBadge() {
    if (controlBar_ == nullptr) {
        return;
    }
    QString text = QStringLiteral("--");
    if (!currentMediaPath_.isEmpty() && controller_ != nullptr) {
        const int width = controller_->videoWidth();
        const int height = controller_->videoHeight();
        if (width > 0 && height > 0) {
            text = QStringLiteral("%1P").arg(height);
        } else if (xc::core::isAudioFile(currentMediaPath_.toStdString())) {
            text = QString::fromUtf8("音频");
        }
    }
    if (text != resolutionText_) {
        resolutionText_ = text;
        controlBar_->setResolutionText(text);
    }
}

void MainWindow::stopPlayback() {
    if (controller_ != nullptr) {
        controller_->stop();
    }
    setPlaying(false);
    positionSec_ = 0.0;
    // 停止后清空画面：软件后端下解码子进程必须一起停掉。
    if (surface_ != nullptr) {
        surface_->clearMedia();
    }
    if (playlistWidget_ != nullptr) {
        playlistWidget_->setPlayingPath(QString());
    }
    updateControlBar();
    updateResolutionBadge();
    notify(QString::fromUtf8("已停止播放"));
}

void MainWindow::activateFile(const QString& path) {
    playlistWidget_->addFiles(QStringList(path));
    playMedia(path);
}

void MainWindow::playMedia(const QString& path) {
    if (controller_ == nullptr || path.isEmpty()) {
        return;
    }
    currentMediaPath_ = path;
    // 新文件从 0 开始计时，避免沿用上一个文件的位置/时长。
    positionSec_ = 0.0;
    durationSec_ = 0.0;
    resolutionText_.clear();
    {
        std::lock_guard<std::mutex> lock(uiStateMutex_);
        pendingPositionSec_ = 0.0;
        pendingDurationSec_ = 0.0;
        pendingPositionValid_ = false;
        pendingDurationValid_ = false;
        pendingPlaybackEnded_ = false;
    }
    updateControlBar();
    updateResolutionBadge();
    const std::string native = path.toStdString();
    // 音频走轻量入口，视频沿用原有探测/修复链路（核心算法不变）。
    const bool audio = xc::core::isAudioFile(native);
    const auto result = audio ? controller_->openAudioFile(native)
                              : controller_->openFile(native);
    if (!result.isOk()) {
        notify(QString::fromUtf8("打开失败：") +
               QString::fromUtf8(result.message.c_str()));
        return;
    }
    loadLyricsFor(path);
    if (playlistWidget_ != nullptr) {
        playlistWidget_->setPlayingPath(path);
    }
    setPlaying(true);
}

void MainWindow::loadLyricsFor(const QString& mediaPath) {
    if (lyricsWidget_ == nullptr) {
        return;
    }
    // 同名 .lrc：优先大小写完全一致，其次尝试 .LRC。
    const QFileInfo info(mediaPath);
    const QString base = info.completeBaseName();
    const QString dir = info.absolutePath();
    QString lrcPath = dir + QStringLiteral("/") + base + QStringLiteral(".lrc");
    if (!QFile::exists(lrcPath)) {
        const QString upper = dir + QStringLiteral("/") + base + QStringLiteral(".LRC");
        if (QFile::exists(upper)) {
            lrcPath = upper;
        }
    }
    if (!QFile::exists(lrcPath)) {
        lyricsWidget_->clearLyrics();
        return;
    }
    QFile file(lrcPath);
    if (!file.open(QIODevice::ReadOnly)) {
        lyricsWidget_->clearLyrics();
        return;
    }
    const QByteArray bytes = file.readAll();
    file.close();
    //  lyrics 常见 UTF-8 / GBK；先用 UTF-8，含替换字符时回退本地编码。
    QString text = QString::fromUtf8(bytes);
    if (text.contains(QChar(0xFFFD))) {
        text = QString::fromLocal8Bit(bytes);
    }
    const std::vector<xc::core::LrcLine> lines =
        xc::core::LrcParser::parse(text.toStdString());
    lyricsWidget_->setLyrics(lines);
    positionCenterOpenButton();
    if (!lines.empty()) {
        notify(QString::fromUtf8("已加载本地歌词"));
    }
}

void MainWindow::openFilesDialog() {
    const QStringList paths = QFileDialog::getOpenFileNames(
        this, QString::fromUtf8("打开本地媒体文件"), QString(),
        QString::fromUtf8(xc::core::mediaFileFilter()));
    if (paths.isEmpty()) {
        return;
    }
    playlistWidget_->addFiles(paths);
    playMedia(paths.first());
}

void MainWindow::openFile(const std::string& path) {
    const QString qpath = QString::fromUtf8(path.c_str());
    playlistWidget_->addFiles(QStringList(qpath));
    playMedia(qpath);
}

// ===================== 跨线程信箱 =====================

void MainWindow::onStatus(const std::string& text) {
    // 本条可能来自播放/修复工作线程：只写信箱，UI 线程定时器负责上屏。
    const QString qtext = QString::fromUtf8(text.c_str());
    std::lock_guard<std::mutex> lock(uiStateMutex_);
    pendingStatus_ = qtext;
    pendingStatusValid_ = true;
}

void MainWindow::onPosition(double seconds) {
    std::lock_guard<std::mutex> lock(uiStateMutex_);
    pendingPositionSec_ = seconds;
    pendingPositionValid_ = true;
}

void MainWindow::onDuration(double seconds) {
    std::lock_guard<std::mutex> lock(uiStateMutex_);
    pendingDurationSec_ = seconds;
    pendingDurationValid_ = true;
}

void MainWindow::onPlaybackEnded() {
    std::lock_guard<std::mutex> lock(uiStateMutex_);
    pendingPlaybackEnded_ = true;
}

void MainWindow::onVideoSource(const std::string& path, double positionSec) {
    // 可能来自 DAV 转换线程 / 后台修复线程：只写信箱，绝不在非 UI 线程碰控件。
    std::lock_guard<std::mutex> lock(uiStateMutex_);
    pendingVideoSource_ = path;
    pendingVideoSourcePosition_ = positionSec;
    pendingVideoSourceValid_ = true;
}

void MainWindow::applyVideoSource(const std::string& path, double positionSec) {
    if (surface_ == nullptr) {
        return;
    }
    if (path.empty()) {
        // 纯音频：无需视频解码，清空画面（歌词层继续工作）。
        surface_->clearMedia();
        return;
    }
    if (controller_ == nullptr) {
        return;
    }
    // 主时钟：有音轨用内核 time-pos（音频时钟）；无音轨回退墙钟。
    surface_->setClockMode(controller_->currentHasAudio()
                               ? VideoSurface::ClockMode::Mpv
                               : VideoSurface::ClockMode::Wall);
    // 代理切换会带上原文件的播放进度；其余场景从 0 起播。
    surface_->setMedia(path, positionSec > 0.0 ? positionSec : 0.0);
}

void MainWindow::flushPendingUiUpdates() {
    QString status;
    bool hasStatus = false;
    bool ended = false;
    bool hasVideoSource = false;
    std::string videoSource;
    double videoSourcePosition = 0.0;
    {
        std::lock_guard<std::mutex> lock(uiStateMutex_);
        if (pendingPositionValid_) {
            positionSec_ = pendingPositionSec_;
            pendingPositionValid_ = false;
        }
        if (pendingDurationValid_) {
            // 不接受到 0 的"时长回退"（loadfile 刚发起时内核还报 0），避免时长闪没。
            if (pendingDurationSec_ > 0.0 || durationSec_ <= 0.0) {
                durationSec_ = pendingDurationSec_;
            }
            pendingDurationValid_ = false;
        }
        if (pendingStatusValid_) {
            status = pendingStatus_;
            pendingStatus_.clear();
            pendingStatusValid_ = false;
            hasStatus = true;
        }
        if (pendingPlaybackEnded_) {
            pendingPlaybackEnded_ = false;
            ended = true;
        }
        if (pendingVideoSourceValid_) {
            videoSource = pendingVideoSource_;
            videoSourcePosition = pendingVideoSourcePosition_;
            pendingVideoSource_.clear();
            pendingVideoSourcePosition_ = 0.0;
            pendingVideoSourceValid_ = false;
            hasVideoSource = true;
        }
    }

    // 媒体源切换必须先于位置刷新：解码子进程启动后才能按新时钟取帧。
    if (hasVideoSource) {
        applyVideoSource(videoSource, videoSourcePosition);
    }

    // 兜底主动轮询：即使工作线程回调因任何原因没有到达，控制条也能正常走时间。
    if (controller_ != nullptr && !currentMediaPath_.isEmpty()) {
        const double polledPosition = controller_->positionSec();
        const double polledDuration = controller_->durationSec();
        positionSec_ = polledPosition;
        if (polledDuration > 0.0) {
            durationSec_ = polledDuration;
        }
    }

    updateControlBar();
    updateResolutionBadge();
    if (hasStatus) {
        notify(status);
    }
    if (ended) {
        positionSec_ = 0.0;
        updateControlBar();
        setPlaying(false);
        notify(QString::fromUtf8("播放结束"));
    }
}

void MainWindow::updateControlBar() {
    if (controlBar_ == nullptr) {
        return;
    }
    controlBar_->updatePosition(positionSec_, durationSec_);
    if (lyricsWidget_ != nullptr && lyricsWidget_->hasLyrics()) {
        lyricsWidget_->updatePosition(positionSec_);
    }
}

void MainWindow::notify(const QString& text) {
    if (text.isEmpty()) {
        return;
    }
    if (surface_ != nullptr) {
        surface_->showToast(text, 4000);
    }
}

// ===================== 默认播放器 / 抽帧 =====================

void MainWindow::maybeAskDefaultPlayer() {
    // QA / 自动化冒烟可用 XC_SKIP_DEFAULT_PROMPT=1 跳过模态对话框。
    if (std::getenv("XC_SKIP_DEFAULT_PROMPT") != nullptr) {
        return;
    }
    // 仅对已安装场景（存在桌面入口）提示；开发构建不打扰。
    const QString desktopEntry =
        QStringLiteral("/usr/share/applications/hqvplayer.desktop");
    if (!QFile::exists(desktopEntry)) {
        return;
    }
    QSettings settings(QStringLiteral("hqvplayer"), QStringLiteral("hqvplayer"));
    if (settings.value(QStringLiteral("defaultPlayerPrompted"), false).toBool()) {
        return;
    }
    settings.setValue(QStringLiteral("defaultPlayerPrompted"), true);

    const int answer = QMessageBox::question(
        this, QString::fromUtf8("设为默认播放器"),
        QString::fromUtf8(
            "是否将 HQvPlayer 设为系统默认的视频和音乐播放器？\n\n"
            "选择“是”将把常见视频与音频格式关联到 HQvPlayer；"
            "之后可在系统设置中更改。"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
    if (answer != QMessageBox::Yes) {
        return;
    }

    const QStringList videoMimes = {
        QStringLiteral("video/mp4"), QStringLiteral("video/x-matroska"),
        QStringLiteral("video/x-msvideo"), QStringLiteral("video/quicktime"),
        QStringLiteral("video/mpeg"), QStringLiteral("video/x-flv"),
        QStringLiteral("video/webm")};
    for (const QString& mime : videoMimes) {
        QProcess::execute(QStringLiteral("xdg-mime"),
                          {QStringLiteral("default"),
                           QStringLiteral("hqvplayer.desktop"), mime});
    }
    // 音频 MIME 由独立方法设置，便于将来单独复用（如菜单入口）。
    maybeAskDefaultMusicPlayer();
    notify(QString::fromUtf8("已尝试设为默认视频和音乐播放器"));
}

void MainWindow::maybeAskDefaultMusicPlayer() {
    // 本方法由默认播放器确认流程调用，只负责把音频 MIME 关联到桌面入口。
    // 独立 QSettings 键供将来单独的“设为默认音乐软件”入口判断使用。
    QSettings settings(QStringLiteral("hqvplayer"), QStringLiteral("hqvplayer"));
    settings.setValue(QStringLiteral("defaultMusicPlayerPrompted"), true);

    const QStringList audioMimes = {
        QStringLiteral("audio/mpeg"),       QStringLiteral("audio/mp4"),
        QStringLiteral("audio/flac"),       QStringLiteral("audio/x-flac"),
        QStringLiteral("audio/x-wav"),      QStringLiteral("audio/wav"),
        QStringLiteral("audio/aac"),        QStringLiteral("audio/ogg"),
        QStringLiteral("audio/x-vorbis+ogg"), QStringLiteral("audio/x-ms-wma"),
        QStringLiteral("audio/x-ape"),      QStringLiteral("audio/midi")};
    for (const QString& mime : audioMimes) {
        QProcess::execute(QStringLiteral("xdg-mime"),
                          {QStringLiteral("default"),
                           QStringLiteral("hqvplayer.desktop"), mime});
    }
}

void MainWindow::takeSnapshot() {
    if (currentMediaPath_.isEmpty()) {
        notify(QString::fromUtf8("请先打开媒体文件"));
        return;
    }
    const char* envDir = std::getenv(kFrameOutputEnv);
    QString outDir;
    if (envDir != nullptr && envDir[0] != '\0') {
        outDir = QString::fromLocal8Bit(envDir);
    } else {
        outDir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) +
                 QStringLiteral("/HQvPlayer/frames");
    }
    QDir().mkpath(outDir);

    const QString base = QFileInfo(currentMediaPath_).completeBaseName();
    // 文件名带时间戳，避免连拍覆盖。
    const QString stamp = QDateTime::currentDateTime().toString(
        QStringLiteral("yyyyMMdd-hhmmss-zzz"));
    const QString output = outDir + QStringLiteral("/") + base +
                           QStringLiteral("-") + stamp + QStringLiteral(".png");

    const char* ffmpegEnv = std::getenv("XC_FFMPEG");
    const std::string ffmpeg =
        (ffmpegEnv != nullptr && ffmpegEnv[0] != '\0')
            ? ffmpegEnv
            : std::string("/opt/hqvplayer/bin/ffmpeg");

    xc::frame::SnapshotRequest request;
    request.sourcePath = currentMediaPath_.toStdString();
    request.outputPath = output.toStdString();
    request.ffmpegPath = ffmpeg;
    request.timeSec = controller_ != nullptr ? controller_->positionSec() : 0.0;
    const xc::frame::ExtractResult result =
        xc::frame::FrameExtractor().snapshot(request);
    if (result.success) {
        notify(QString::fromUtf8("已保存截图：") + output);
    } else {
        notify(QString::fromUtf8("截图失败：") +
               QString::fromUtf8(result.message.c_str()));
    }
}

void MainWindow::batchExtract() {
    if (currentMediaPath_.isEmpty()) {
        notify(QString::fromUtf8("请先打开视频文件"));
        return;
    }
    const double duration = durationSec_;
    if (duration <= 0.0) {
        notify(QString::fromUtf8("尚不知道媒体时长，稍后重试"));
        return;
    }

    bool ok = false;
    const double start = QInputDialog::getDouble(
        this, QString::fromUtf8("批量抽帧"), QString::fromUtf8("起始时间（秒）："),
        0.0, 0.0, duration, 2, &ok);
    if (!ok) {
        return;
    }
    const double span = QInputDialog::getDouble(
        this, QString::fromUtf8("批量抽帧"),
        QString::fromUtf8("抽取时长（秒，0 表示到结尾）："),
        duration - start, 0.0, duration - start, 2, &ok);
    if (!ok) {
        return;
    }
    const double fps = QInputDialog::getDouble(
        this, QString::fromUtf8("批量抽帧"),
        QString::fromUtf8("每秒抽帧数（如 1 表示每秒 1 帧）："),
        1.0, 0.1, 30.0, 2, &ok);
    if (!ok) {
        return;
    }
    const int count = QInputDialog::getInt(
        this, QString::fromUtf8("批量抽帧"),
        QString::fromUtf8("最多导出帧数（防止过多）："), 200, 1, 10000, 1, &ok);
    if (!ok) {
        return;
    }

    const char* envDir = std::getenv(kFrameOutputEnv);
    QString baseDir;
    if (envDir != nullptr && envDir[0] != '\0') {
        baseDir = QString::fromLocal8Bit(envDir);
    } else {
        baseDir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) +
                  QStringLiteral("/HQvPlayer/frames");
    }
    const QString stamp = QDateTime::currentDateTime().toString(
        QStringLiteral("yyyyMMdd-hhmmss"));
    const QString outDir = baseDir + QStringLiteral("/batch-") + stamp;
    QDir().mkpath(outDir);

    const char* ffmpegEnv = std::getenv("XC_FFMPEG");
    const std::string ffmpeg =
        (ffmpegEnv != nullptr && ffmpegEnv[0] != '\0')
            ? ffmpegEnv
            : std::string("/opt/hqvplayer/bin/ffmpeg");

    xc::frame::BatchRequest request;
    request.sourcePath = currentMediaPath_.toStdString();
    request.outputDir = outDir.toStdString();
    request.ffmpegPath = ffmpeg;
    request.startSec = start;
    // 用帧数上限反推实际时长，避免一次导出过多。
    const double effectiveSpan =
        (span <= 0.0) ? (duration - start)
                      : std::min(span, duration - start);
    request.durationSec = std::min(effectiveSpan, static_cast<double>(count) / fps);
    request.fps = fps;
    request.prefix = QStringLiteral("frame-").toStdString();

    const xc::frame::ExtractResult result =
        xc::frame::FrameExtractor().batch(request);
    if (result.success) {
        notify(QString::fromUtf8("批量抽帧完成，共 %1 帧：%2")
                   .arg(result.frameCount)
                   .arg(outDir));
    } else {
        notify(QString::fromUtf8("批量抽帧失败：") +
               QString::fromUtf8(result.message.c_str()));
    }
}

}  // namespace xc::ui
