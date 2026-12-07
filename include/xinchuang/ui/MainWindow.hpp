#pragma once

#include <QMainWindow>

#include <memory>
#include <string>

class QEvent;
class QPushButton;
class QResizeEvent;
class QShowEvent;
class QSplitter;
class QTabWidget;
class QTimer;
class QWidget;

namespace xc::app {
class PlaybackController;
}

namespace xc::ui {

class DirectoryBrowserWidget;
class PlaylistWidget;
class PlayerControlBar;
class StatusBar;
class VideoSurface;

// 主窗口：视频区（含中央打开按钮）+ 控制条 + 右侧（播放列表 / 文件浏览）+ 状态栏。
// 仅通过回调与编排层通信，不持有播放内核实现。
class MainWindow : public QMainWindow {
public:
    explicit MainWindow(std::unique_ptr<xc::app::PlaybackController> controller,
                        QWidget* parent = nullptr);
    ~MainWindow() override;

    void openFile(const std::string& path);

    // 由 PlaybackCallbacks 调用，内部用 QueuedConnection 投掷到 UI 线程。
    void onStatus(const std::string& text);
    void onPosition(double seconds);
    void onDuration(double seconds);

protected:
    // 视频区中央按钮随窗口/分隔条变化重新居中。
    void resizeEvent(QResizeEvent* event) override;
    // 首次显示时布局才完成，需要延迟一帧再定位中央按钮。
    void showEvent(QShowEvent* event) override;
    // 监听视频区尺寸变化以重新居中；鼠标移动作为全屏唤出的补充。
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void wireCallbacks();
    void openFilesDialog();
    void activateFile(const QString& path);
    void setPlaying(bool playing);
    void toggleRightList();
    void positionCenterOpenButton();
    void maybeAskDefaultPlayer();

    QWidget* centralWidget_{nullptr};
    QSplitter* splitter_{nullptr};
    VideoSurface* surface_{nullptr};
    QPushButton* centerOpenButton_{nullptr};
    QTabWidget* rightTabs_{nullptr};
    PlaylistWidget* playlistWidget_{nullptr};
    DirectoryBrowserWidget* directoryBrowser_{nullptr};
    PlayerControlBar* controlBar_{nullptr};
    StatusBar* statusBarWidget_{nullptr};
    QTimer* controlBarHideTimer_{nullptr};
    QTimer* fullscreenMouseTimer_{nullptr};
    std::unique_ptr<xc::app::PlaybackController> controller_;
    double durationSec_{0.0};
    bool playing_{false};
    bool listVisible_{true};
};

}  // namespace xc::ui
