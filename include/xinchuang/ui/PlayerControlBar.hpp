#pragma once

#include <QWidget>

#include <functional>

class QLabel;
class QPushButton;
class QSlider;

namespace xc::ui {

// 简洁控制条（PotPlayer / 快播风格）：打开、播放、暂停、停止、seek、音量。
// 所有操作通过回调解耦，UI 不持有播放器实现。
class PlayerControlBar : public QWidget {
public:
    explicit PlayerControlBar(QWidget* parent = nullptr);

    using VoidCallback = std::function<void()>;
    void setCallbacks(VoidCallback onPlay, VoidCallback onPause,
                      VoidCallback onStop, std::function<void(double)> onSeek,
                      std::function<void(int)> onVolume);
    // 用户点击「打开」时回调，由 MainWindow 弹出文件对话框。
    void setOpenFileCallback(VoidCallback onOpenFile);

    void updatePosition(double positionSec, double durationSec);
    // 播放 / 暂停状态切换时高亮对应按钮。
    void setPlayingState(bool playing);

private:
    QPushButton* openButton_{nullptr};
    QPushButton* playButton_{nullptr};
    QPushButton* pauseButton_{nullptr};
    QPushButton* stopButton_{nullptr};
    QSlider* seekSlider_{nullptr};
    QSlider* volumeSlider_{nullptr};
    QLabel* timeLabel_{nullptr};
    bool sliderDragging_{false};
    VoidCallback onPlay_;
    VoidCallback onPause_;
    VoidCallback onStop_;
    VoidCallback onOpenFile_;
    std::function<void(double)> onSeek_;
    std::function<void(int)> onVolume_;
};

}  // namespace xc::ui
