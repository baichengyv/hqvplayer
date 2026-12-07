#pragma once

#include <QWidget>

#include <functional>

class QComboBox;
class QLabel;
class QPushButton;
class QSlider;

namespace xc::ui {

// 简洁控制条（PotPlayer / 快播风格）：快退、播放/暂停切换、快进、停止、
// 进度、音量、倍速、全屏、列表收放。所有操作通过回调解耦，UI 不持有播放器实现。
// 注意：打开视频入口已移至视频区中央大按钮，控制条不再放置打开按钮。
class PlayerControlBar : public QWidget {
public:
    explicit PlayerControlBar(QWidget* parent = nullptr);

    using VoidCallback = std::function<void()>;

    // 控制条回调集合。
    //   onTogglePlayPause : 播放/暂停合并按钮的切换回调
    //   onStop            : 停止
    //   onSeek            : 绝对跳转（秒）
    //   onVolume          : 音量（0-100）
    //   onSeekBy          : 相对跳转（秒，负值快退、正值快进）
    //   onFullscreen      : 全屏切换
    //   onSpeed           : 倍速变化（1.0 / 1.25 / 1.5 / 2 / 4 / 8 / 16）
    void setCallbacks(VoidCallback onTogglePlayPause, VoidCallback onStop,
                      std::function<void(double)> onSeek,
                      std::function<void(int)> onVolume,
                      std::function<void(double)> onSeekBy,
                      VoidCallback onFullscreen,
                      std::function<void(double)> onSpeed);

    // 右侧列表收放按钮回调。
    void setToggleListCallback(VoidCallback onToggleList);

    void updatePosition(double positionSec, double durationSec);
    // 播放 / 暂停合并按钮的文字与选中态同步。
    void setPlayingState(bool playing);
    // 全屏按钮文字同步。
    void setFullscreenState(bool fullscreen);
    // 列表按钮文字同步：arg 为当前列表是否可见。
    void setListVisibleState(bool visible);

private:
    QPushButton* playPauseButton_{nullptr};
    QPushButton* stopButton_{nullptr};
    QPushButton* rewindButton_{nullptr};
    QPushButton* forwardButton_{nullptr};
    QPushButton* fullscreenButton_{nullptr};
    QPushButton* listButton_{nullptr};
    QSlider* seekSlider_{nullptr};
    QSlider* volumeSlider_{nullptr};
    QComboBox* speedCombo_{nullptr};
    QLabel* timeLabel_{nullptr};
    bool sliderDragging_{false};
    bool playing_{false};
    VoidCallback onTogglePlayPause_;
    VoidCallback onStop_;
    VoidCallback onFullscreen_;
    VoidCallback onToggleList_;
    std::function<void(double)> onSeek_;
    std::function<void(int)> onVolume_;
    std::function<void(double)> onSeekBy_;
    std::function<void(double)> onSpeed_;
};

}  // namespace xc::ui
