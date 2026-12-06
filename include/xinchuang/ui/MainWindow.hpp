#pragma once

#include <QMainWindow>

#include <memory>
#include <string>

class QSplitter;
class QWidget;

namespace xc::app {
class PlaybackController;
}

namespace xc::ui {

class PlaylistWidget;
class PlayerControlBar;
class StatusBar;
class VideoSurface;

// 主窗口：视频区 + 控制条 + 右侧播放列表 + 状态栏（PotPlayer 简洁布局）。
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

private:
    void wireCallbacks();
    void openFilesDialog();

    QWidget* centralWidget_{nullptr};
    QSplitter* splitter_{nullptr};
    VideoSurface* surface_{nullptr};
    PlaylistWidget* playlistWidget_{nullptr};
    PlayerControlBar* controlBar_{nullptr};
    StatusBar* statusBarWidget_{nullptr};
    std::unique_ptr<xc::app::PlaybackController> controller_;
    double durationSec_{0.0};
};

}  // namespace xc::ui
