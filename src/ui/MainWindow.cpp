#include "xinchuang/ui/MainWindow.hpp"

#include <QFileDialog>
#include <QMetaObject>
#include <QSplitter>
#include <QString>
#include <QStringList>
#include <QVBoxLayout>

#include <utility>

#include "xinchuang/core/Types.hpp"  // Result<void> 完整定义（PlaybackController 接口返回）。
#include "xinchuang/app/PlaybackController.hpp"
#include "xinchuang/ui/PlayerControlBar.hpp"
#include "xinchuang/ui/PlaylistWidget.hpp"
#include "xinchuang/ui/StatusBar.hpp"
#include "xinchuang/ui/VideoSurface.hpp"

namespace xc::ui {
namespace {

// 全局深色主题：PotPlayer 的紧凑与快播的简洁，强调色克制使用。
const char* kAppStyle = R"(
QMainWindow, QWidget { background: #1b1b1f; color: #dcdce0; }
QStatusBar { background: #16161a; color: #9a9aa4; border-top: 1px solid #2c2c33; }
QSplitter::handle { background: #2c2c33; width: 2px; }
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

    // 右侧：播放列表（默认较窄，可拖动分隔条调整）。
    playlistWidget_ = new PlaylistWidget(splitter_);
    playlistWidget_->setMinimumWidth(160);
    splitter_->addWidget(leftPane);
    splitter_->addWidget(playlistWidget_);
    splitter_->setStretchFactor(0, 1);
    splitter_->setStretchFactor(1, 0);
    splitter_->setSizes({820, 260});

    rootLayout->addWidget(splitter_, 1);

    statusBarWidget_ = new StatusBar(this);
    setStatusBar(statusBarWidget_);

    wireCallbacks();
    if (controller_ != nullptr) {
        controller_->attachVideoWindow(
            reinterpret_cast<void*>(surface_->windowHandleValue()));
    }
    setWindowTitle(QString::fromUtf8("HQvPlayer · 本地视频"));
    resize(1120, 680);
}

MainWindow::~MainWindow() = default;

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
                controlBar_->setPlayingState(false);
                statusBarWidget_->showStatus(QString::fromUtf8("播放结束"));
            },
            Qt::QueuedConnection);
    };
    controller_->setCallbacks(callbacks);

    controlBar_->setOpenFileCallback([this]() { openFilesDialog(); });
    controlBar_->setCallbacks(
        [this]() {
            if (controller_) {
                controller_->play();
                controlBar_->setPlayingState(true);
            }
        },
        [this]() {
            if (controller_) {
                controller_->pause();
                controlBar_->setPlayingState(false);
            }
        },
        [this]() {
            if (controller_) {
                controller_->stop();
                controlBar_->setPlayingState(false);
                controlBar_->updatePosition(0.0, durationSec_);
            }
        },
        [this](double sec) {
            if (controller_) controller_->seek(sec);
        },
        [this](int volume) {
            if (controller_) controller_->setVolume(volume);
        });

    playlistWidget_->setActivateCallback([this](const QString& path) {
        if (controller_) {
            controller_->openFile(path.toStdString());
            controlBar_->setPlayingState(true);
        }
    });
    playlistWidget_->setFilesDroppedCallback([this](const QStringList& paths) {
        if (controller_ && !paths.isEmpty()) {
            controller_->openFile(paths.first().toStdString());
            controlBar_->setPlayingState(true);
        }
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
    if (controller_) {
        controller_->openFile(paths.first().toStdString());
        controlBar_->setPlayingState(true);
    }
}

void MainWindow::openFile(const std::string& path) {
    if (controller_ == nullptr) {
        return;
    }
    const QString qpath = QString::fromUtf8(path.c_str());
    playlistWidget_->addFiles(QStringList(qpath));
    controller_->openFile(path);
    controlBar_->setPlayingState(true);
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
