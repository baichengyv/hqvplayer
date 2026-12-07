#include "xinchuang/ui/MainWindow.hpp"

#include <QFileDialog>
#include <QMetaObject>
#include <QSplitter>
#include <QString>
#include <QStringList>
#include <QTabWidget>
#include <QVBoxLayout>
#include <Qt>

#include <algorithm>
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
QTabBar::tab:hover:!selected { background: #334d70; color: #e2e9f2; }
)";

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

    // 左侧：视频渲染区 + 控制条。
    auto* leftPane = new QWidget(splitter_);
    auto* leftLayout = new QVBoxLayout(leftPane);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(0);
    surface_ = new VideoSurface(leftPane);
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

    wireCallbacks();
    if (controller_ != nullptr) {
        controller_->attachVideoWindow(
            reinterpret_cast<void*>(surface_->windowHandleValue()));
    }
    setWindowTitle(QString::fromUtf8("HQvPlayer"));
    resize(1180, 680);
}

MainWindow::~MainWindow() = default;

void MainWindow::setPlaying(bool playing) {
    playing_ = playing;
    controlBar_->setPlayingState(playing);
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

    controlBar_->setOpenFileCallback([this]() { openFilesDialog(); });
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
        // 全屏切换：控制条保持在视频下方，不做悬浮覆盖。
        [this]() {
            if (isFullScreen()) {
                showNormal();
                controlBar_->setFullscreenState(false);
            } else {
                showFullScreen();
                controlBar_->setFullscreenState(true);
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

}  // namespace xc::ui
