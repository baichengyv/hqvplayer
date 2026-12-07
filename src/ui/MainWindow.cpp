#include "xinchuang/ui/MainWindow.hpp"

#include <QApplication>
#include <QCursor>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QMessageBox>
#include <QMetaObject>
#include <QMouseEvent>
#include <QProcess>
#include <QPoint>
#include <QPushButton>
#include <QSettings>
#include <QShowEvent>
#include <QStatusBar>
#include <QSplitter>
#include <QString>
#include <QStringList>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <Qt>

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "xinchuang/core/Types.hpp"  // Result<void> 完整定义（PlaybackController 接口返回）。
#include "xinchuang/app/PlaybackController.hpp"
#include "xinchuang/ui/DirectoryBrowserWidget.hpp"
#include "xinchuang/ui/PlayerControlBar.hpp"
#include "xinchuang/ui/PlaylistWidget.hpp"
#include "xinchuang/ui/StatusBar.hpp"
#include "xinchuang/ui/VideoSurface.hpp"

namespace xc::ui {
namespace {

// 全局灰蓝主题：深灰蓝底 + 明亮蓝灰点缀，整体圆润。
const char* kAppStyle = R"(
QMainWindow, QWidget { background: #232a36; color: #e2e9f2; }
QStatusBar { background: #2b3444; color: #9fb0c6; border-top: 1px solid #3c4a5e; }
QSplitter::handle { background: #3c4a5e; width: 2px; }
QTabWidget::pane {
    background: #232a36; border: 1px solid #3c4a5e; border-radius: 12px;
    top: -1px;
}
QTabBar::tab {
    background: #2b3444; color: #9fb0c6; border: 1px solid #3c4a5e;
    border-radius: 12px; padding: 6px 16px; margin: 2px;
}
QTabBar::tab:selected {
    background: #3d5f8a; color: #ffffff; border-color: #7aa5d8;
}
QTabBar::tab:hover:!selected { background: #334d70; color: #9dc0ec; }
QPushButton#centerOpenButton {
    background: #3d5f8a; color: #ffffff; border: 1px solid #7aa5d8;
    border-radius: 24px; padding: 10px 26px; font-size: 15px;
}
QPushButton#centerOpenButton:hover {
    background: #4a72a8; border-color: #9dc0ec; color: #ffffff;
}
)";

// 全屏时鼠标移到屏幕底边多少像素内显示控制条。
constexpr int kFullscreenBottomZone = 90;
// 控制条自动隐藏延时（毫秒）。
constexpr int kControlBarHideMs = 2600;

}  // namespace

MainWindow::MainWindow(
    std::unique_ptr<xc::app::PlaybackController> controller, QWidget* parent)
    : QMainWindow(parent), controller_(std::move(controller)) {
    setStyleSheet(QString::fromUtf8(kAppStyle));

    centralWidget_ = new QWidget(this);
    setCentralWidget(centralWidget_);
    auto* rootLayout = new QVBoxLayout(centralWidget_);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    splitter_ = new QSplitter(Qt::Horizontal, centralWidget_);

    // 左侧：视频渲染区 + 中央打开按钮 + 控制条。
    auto* leftPane = new QWidget(splitter_);
    auto* leftLayout = new QVBoxLayout(leftPane);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(0);
    surface_ = new VideoSurface(leftPane);
    // 中央大按钮作为 surface 的兄弟控件覆盖其上，避免被 mpv 渲染窗口遮挡。
    centerOpenButton_ = new QPushButton(QString::fromUtf8("＋  打开视频"), leftPane);
    centerOpenButton_->setObjectName(QStringLiteral("centerOpenButton"));
    centerOpenButton_->setToolTip(QString::fromUtf8("打开本地视频文件"));
    centerOpenButton_->setCursor(Qt::PointingHandCursor);
    controlBar_ = new PlayerControlBar(leftPane);
    leftLayout->addWidget(surface_, 1);
    leftLayout->addWidget(controlBar_);

    // 右侧：播放列表 / 文件浏览两个标签页（默认较窄，可拖动分隔条调整）。
    rightTabs_ = new QTabWidget(splitter_);
    playlistWidget_ = new PlaylistWidget(rightTabs_);
    directoryBrowser_ = new DirectoryBrowserWidget(rightTabs_);
    rightTabs_->addTab(playlistWidget_, QString::fromUtf8("播放列表"));
    rightTabs_->addTab(directoryBrowser_, QString::fromUtf8("文件浏览"));
    rightTabs_->setMinimumWidth(200);
    splitter_->addWidget(leftPane);
    splitter_->addWidget(rightTabs_);
    splitter_->setStretchFactor(0, 1);
    splitter_->setStretchFactor(1, 0);
    splitter_->setSizes({820, 300});

    rootLayout->addWidget(splitter_, 1);

    statusBarWidget_ = new StatusBar(this);
    setStatusBar(statusBarWidget_);

    controlBarHideTimer_ = new QTimer(this);
    controlBarHideTimer_->setSingleShot(true);
    connect(controlBarHideTimer_, &QTimer::timeout, this, [this]() {
        if (!isFullScreen()) {
            return;
        }
        // 鼠标仍停留在底边时不要隐藏，否则会出现"唤出后马上消失"。
        const QPoint local = mapFromGlobal(QCursor::pos());
        if (local.y() >= height() - kFullscreenBottomZone) {
            controlBarHideTimer_->start(kControlBarHideMs);
            return;
        }
        controlBar_->hide();
    });

    // mpv 使用原生 X11 子窗口，可能吞掉 Qt 的 MouseMove 事件。
    // 用定时器主动轮询鼠标位置，保证全屏下控制条始终能靠底边唤出。
    fullscreenMouseTimer_ = new QTimer(this);
    fullscreenMouseTimer_->setInterval(150);
    connect(fullscreenMouseTimer_, &QTimer::timeout, this, [this]() {
        if (!isFullScreen()) {
            return;
        }
        const QPoint local = mapFromGlobal(QCursor::pos());
        if (local.y() >= height() - kFullscreenBottomZone) {
            if (!controlBar_->isVisible()) {
                controlBar_->show();
                controlBar_->raise();
            }
            controlBarHideTimer_->start(kControlBarHideMs);
        }
    });

    wireCallbacks();
    if (controller_ != nullptr) {
        controller_->attachVideoWindow(
            reinterpret_cast<void*>(surface_->windowHandleValue()));
    }
    setWindowTitle(QString::fromUtf8("HQvPlayer"));
    resize(1180, 680);
    positionCenterOpenButton();

    // 监听视频区尺寸变化，确保中央按钮在任意布局状态下都能重新居中。
    if (surface_ != nullptr) {
        surface_->installEventFilter(this);
    }
    qApp->installEventFilter(this);
    setMouseTracking(true);
    centralWidget_->setMouseTracking(true);
    surface_->setMouseTracking(true);

    // 安装完成后首次启动询问是否设为默认播放器（延迟到事件循环，避免阻塞首帧）。
    QTimer::singleShot(0, this, [this]() { maybeAskDefaultPlayer(); });
}

MainWindow::~MainWindow() {
    if (qApp != nullptr) {
        qApp->removeEventFilter(this);
    }
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    // 布局在事件回调之后才激活，延迟一帧读取 surface 的真实几何。
    QTimer::singleShot(0, this, [this]() { positionCenterOpenButton(); });
}

void MainWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    // 首次显示时 splitter 才真正布局完成，延迟定位中央按钮。
    QTimer::singleShot(0, this, [this]() { positionCenterOpenButton(); });
}

void MainWindow::positionCenterOpenButton() {
    if (centerOpenButton_ == nullptr || surface_ == nullptr) {
        return;
    }
    // surface 与按钮同为 leftPane 子控件，用 surface 在 leftPane 中的几何中心定位。
    const QRect surfaceRect = surface_->geometry();
    const QSize buttonSize = centerOpenButton_->sizeHint();
    const int x = surfaceRect.left() + (surfaceRect.width() - buttonSize.width()) / 2;
    const int y = surfaceRect.top() + (surfaceRect.height() - buttonSize.height()) / 2;
    centerOpenButton_->setGeometry(x, y, buttonSize.width(), buttonSize.height());
    centerOpenButton_->raise();
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    // 视频区自身尺寸变化（splitter 拖动 / 进入退出全屏）后重新居中按钮。
    if (watched == surface_ && event->type() == QEvent::Resize) {
        QTimer::singleShot(0, this, [this]() { positionCenterOpenButton(); });
    }
    // 注意：安装在 qApp 上的过滤器，watched 是实际接收事件的对象，不是 qApp。
    // 这里不再判断 watched == qApp，作为定时器轮询的补充即时响应鼠标移动。
    if (event->type() == QEvent::MouseMove && isFullScreen()) {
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
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::setPlaying(bool playing) {
    playing_ = playing;
    controlBar_->setPlayingState(playing);
    // 开始播放后隐藏中央打开按钮，停止/播放结束时恢复。
    if (centerOpenButton_ != nullptr) {
        centerOpenButton_->setVisible(!playing);
    }
}

void MainWindow::toggleRightList() {
    listVisible_ = !listVisible_;
    rightTabs_->setVisible(listVisible_);
    controlBar_->setListVisibleState(listVisible_);
}

void MainWindow::activateFile(const QString& path) {
    playlistWidget_->addFiles(QStringList(path));
    if (controller_ == nullptr || path.isEmpty()) {
        return;
    }
    controller_->openFile(path.toStdString());
    setPlaying(true);
}

void MainWindow::wireCallbacks() {
    if (controller_ == nullptr) {
        return;
    }

    xc::app::PlaybackCallbacks callbacks;
    callbacks.onStatus = [this](const std::string& text) { onStatus(text); };
    callbacks.onPosition = [this](double position) { onPosition(position); };
    callbacks.onDuration = [this](double duration) { onDuration(duration); };
    callbacks.onPlaybackEnded = [this]() {
        QMetaObject::invokeMethod(
            this,
            [this]() {
                controlBar_->updatePosition(0.0, durationSec_);
                setPlaying(false);
                statusBarWidget_->showStatus(QString::fromUtf8("播放结束"));
            },
            Qt::QueuedConnection);
    };
    controller_->setCallbacks(callbacks);

    connect(centerOpenButton_, &QPushButton::clicked, this,
            [this]() { openFilesDialog(); });
    controlBar_->setToggleListCallback([this]() { toggleRightList(); });
    controlBar_->setCallbacks(
        // 播放 / 暂停合并按钮：按 MainWindow 当前状态切换。
        [this]() {
            if (controller_ == nullptr) {
                return;
            }
            if (playing_) {
                controller_->pause();
                setPlaying(false);
            } else {
                controller_->play();
                setPlaying(true);
            }
        },
        [this]() {
            if (controller_) {
                controller_->stop();
                setPlaying(false);
                controlBar_->updatePosition(0.0, durationSec_);
            }
        },
        [this](double sec) {
            if (controller_) controller_->seek(sec);
        },
        [this](int volume) {
            if (controller_) controller_->setVolume(volume);
        },
        // 相对跳转：钳制到 [0, durationSec_]。
        [this](double delta) {
            if (controller_ == nullptr) {
                return;
            }
            double target = controller_->positionSec() + delta;
            target = std::max(0.0, target);
            if (durationSec_ > 0.0) {
                target = std::min(target, durationSec_);
            }
            controller_->seek(target);
        },
        // 全屏切换：进入时隐藏右侧列表与底部状态栏，控制条短暂显示后自动隐藏，
        // 鼠标移到屏幕底边可随时唤出；退出时恢复列表、状态栏与控制条。
        [this]() {
            if (isFullScreen()) {
                showNormal();
                fullscreenMouseTimer_->stop();
                controlBarHideTimer_->stop();
                controlBar_->setFullscreenState(false);
                controlBar_->show();
                controlBar_->raise();
                rightTabs_->setVisible(listVisible_);
                if (statusBar() != nullptr) {
                    statusBar()->show();
                }
                QTimer::singleShot(
                    0, this, [this]() { positionCenterOpenButton(); });
            } else {
                showFullScreen();
                controlBar_->setFullscreenState(true);
                rightTabs_->hide();
                if (statusBar() != nullptr) {
                    statusBar()->hide();
                }
                controlBar_->show();
                controlBar_->raise();
                fullscreenMouseTimer_->start();
                controlBarHideTimer_->start(kControlBarHideMs);
                QTimer::singleShot(
                    0, this, [this]() { positionCenterOpenButton(); });
            }
        },
        [this](double speed) {
            if (controller_) controller_->setSpeed(speed);
        });

    playlistWidget_->setActivateCallback(
        [this](const QString& path) { activateFile(path); });
    playlistWidget_->setFilesDroppedCallback([this](const QStringList& paths) {
        if (controller_ != nullptr && !paths.isEmpty()) {
            activateFile(paths.first());
        }
    });

    directoryBrowser_->setFileActivatedCallback(
        [this](const QString& path) { activateFile(path); });
    directoryBrowser_->setFilesAddedCallback([this](const QStringList& paths) {
        playlistWidget_->addFiles(paths);
    });
}

void MainWindow::openFilesDialog() {
    const QStringList paths = QFileDialog::getOpenFileNames(
        this, QString::fromUtf8("打开本地视频"), QString(),
        QString::fromUtf8(
            "视频文件 (*.mp4 *.mkv *.avi *.mov *.ts *.flv *.webm *.m4v *.wmv *.mpg *.mpeg);;所有文件 (*)"));
    if (paths.isEmpty()) {
        return;
    }
    playlistWidget_->addFiles(paths);
    if (controller_ != nullptr) {
        controller_->openFile(paths.first().toStdString());
        setPlaying(true);
    }
}

void MainWindow::openFile(const std::string& path) {
    if (controller_ == nullptr) {
        return;
    }
    const QString qpath = QString::fromUtf8(path.c_str());
    playlistWidget_->addFiles(QStringList(qpath));
    controller_->openFile(path);
    setPlaying(true);
}

void MainWindow::onStatus(const std::string& text) {
    const QString qtext = QString::fromUtf8(text.c_str());
    QMetaObject::invokeMethod(
        this,
        [this, qtext]() { statusBarWidget_->showStatus(qtext); },
        Qt::QueuedConnection);
}

void MainWindow::onPosition(double seconds) {
    QMetaObject::invokeMethod(
        this,
        [this, seconds]() { controlBar_->updatePosition(seconds, durationSec_); },
        Qt::QueuedConnection);
}

void MainWindow::onDuration(double seconds) {
    QMetaObject::invokeMethod(
        this,
        [this, seconds]() {
            durationSec_ = seconds;
            controlBar_->updatePosition(0.0, seconds);
        },
        Qt::QueuedConnection);
}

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
            "是否将 HQvPlayer 设为系统默认视频播放器？\n\n"
            "选择“是”将把常见视频格式关联到 HQvPlayer；之后可在系统设置中更改。"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
    if (answer != QMessageBox::Yes) {
        return;
    }

    const QStringList mimeTypes = {
        QStringLiteral("video/mp4"), QStringLiteral("video/x-matroska"),
        QStringLiteral("video/x-msvideo"), QStringLiteral("video/quicktime"),
        QStringLiteral("video/mpeg"), QStringLiteral("video/x-flv"),
        QStringLiteral("video/webm")};
    for (const QString& mime : mimeTypes) {
        QProcess::execute(QStringLiteral("xdg-mime"),
                          {QStringLiteral("default"),
                           QStringLiteral("hqvplayer.desktop"), mime});
    }
    statusBarWidget_->showStatus(QString::fromUtf8("已尝试设为默认视频播放器"));
}

}  // namespace xc::ui
