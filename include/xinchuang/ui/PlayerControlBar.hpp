#pragma once

#include <QString>
#include <QWidget>

#include <functional>

class QHBoxLayout;
class QLabel;
class QMenu;
class QPaintEvent;
class QResizeEvent;
class QSlider;
class QSpacerItem;
class QToolButton;
class QVBoxLayout;
class QAction;

namespace xc::ui {

class SeekSlider;

// 控制栏（0.6.0 重写，严格按设计稿；0.6.1 起停止键上栏；0.7.0 起功能对调 + 按宽降级）。
//
// 上行：[00:00] [========SeekSlider========] [00:00]
// 下行：|快退|播放暂停|停止|快进|   |上一个|下一个| ...... 静音 音量 倍速
//       分辨率徽标 全屏 列表 画中画 更多
//
// 0.7.0 的功能对调（用户按截图明确要求）：
//   * 外侧一对（播放键左右，图标 |◀ / ▶|，Glyph::PrevFrame / NextFrame）
//     改为 **快退 10 秒 / 快进 10 秒**；
//   * 内侧一对（图标 ◀◀ / ▶▶，Glyph::PrevItem / NextItem）
//     是 **上一个 / 下一个**（沿用 0.6.x 的 onPrevItem / onNextItem）。
//   * 逐帧步进功能没有丢：移到「⋯」更多菜单的「上一帧 / 下一帧」，
//     点击走既有 stepFrame(±1)。
//
// 0.7.0 的按宽分级降级：控制栏不再只在迷你窗里才收窄。applyResponsiveLayout()
// 按自身可用宽度逐级隐藏右侧功能键，顺序为
//   音量滑条（保留静音键）→ 分辨率徽标 → 画中画 → 倍速 → 列表键 → 「⋯」更多键永远保留，
// 左侧 6 键与进度条任何宽度都保留；极端窄时再压缩按钮尺寸与间距（仍保证 ≥4px 间距）。
// 被隐藏的功能一律补进「⋯」菜单，功能一个不丢。
//
// 停止键在「无媒体」时置灰不可点，状态由既有 setPlayingState/updatePosition
// 两条状态更新链路驱动（不另造状态机）。
// 所有图标来自 IconFactory（交付 Qt 没有 QtSvg，禁止用 SVG/Unicode 拼图）。
// 所有按钮 setProperty("xcNoDrag", true)，配合 FramelessWindow 的白名单
// 保证「按在按钮上拖动不会移动窗口」。
class PlayerControlBar : public QWidget {
    Q_OBJECT
public:
    struct Callbacks {
        std::function<void()> onPrevFrame;
        std::function<void()> onTogglePlayPause;
        std::function<void()> onNextFrame;
        std::function<void()> onPrevItem;
        std::function<void()> onNextItem;
        // 0.7.0：外侧一对键的新语义（相对 seek ±10 秒）。
        std::function<void()> onRewind;
        std::function<void()> onForward;
        std::function<void(double)> onSeek;      // 绝对秒
        std::function<void(double)> onSeekBy;    // 相对秒（帧步进用 ±1/fps）
        std::function<void(int)> onVolume;       // 0..100
        std::function<void()> onMute;
        std::function<void(double)> onSpeed;
        std::function<void()> onFullscreen;
        std::function<void()> onTogglePlaylist;
        std::function<void()> onPip;
        std::function<void()> onResolutionInfo;
        std::function<void()> onStop;
        std::function<void()> onSnapshot;
        std::function<void()> onBatch;
    };

    explicit PlayerControlBar(QWidget* parent = nullptr);

    void setCallbacks(Callbacks callbacks);

    void setPlayingState(bool playing);
    void setFullscreenState(bool fullscreen);
    void setPlaylistVisibleState(bool visible);
    void setPipState(bool on);
    void setSpeedLabel(double speed);
    void setVolumeValue(int volume);
    void setMutedState(bool muted);
    void setResolutionText(const QString& text);

    // 紧凑模式（迷你窗）：360×202 里放不下完整两行按钮，只保留
    // 进度、播放/暂停、静音、音量、画中画与「⋯」，其余控件隐藏（B13）。
    void setCompactMode(bool on);
    // 0.7.0：外部（MainWindow）告知控制栏「实际能用的宽度」。
    // 传 0 表示回退到「用控制栏自身 width()」，即完全自适应。
    void setAvailableWidth(int width);
    void updatePosition(double positionSec, double durationSec);
    // 当前所处的降级级别（0=完整；1..5=逐级隐藏；6=仅剩静音+更多；7=再压缩尺寸）。
    // 供自测断言用。
    int narrowLevel() const { return narrowLevel_; }

signals:
    void resolutionLabelClicked();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    QToolButton* makeButton(const QString& objectName, int size, int iconSize);
    void buildMoreMenu();
    void buildSpeedMenu();
    // 往指定菜单里填入倍速项（按钮菜单与「⋯」子菜单各填一份，行为完全一致）。
    void populateSpeedMenu(QMenu* menu);
    void popupAbove(QMenu* menu, QWidget* anchor);
    void applyVolumeIcon();
    // 按当前「是否已载入媒体」刷新停止键的图标着色与可点状态。
    // 调用点只有既有的两条状态更新链路（setPlayingState / updatePosition），
    // 不新增状态机，也不引入定时器轮询。
    void refreshStopEnabled();
    // 0.7.0：按可用宽度计算并应用降级级别，同时同步「⋯」菜单里的补齐入口。
    void applyResponsiveLayout();
    int requiredWidthForLevel(int level, bool tight) const;
    void applyButtonSizes(bool tight);
    void updateMoreMenuForLevel();

    SeekSlider* seek_ = nullptr;
    QToolButton* prevFrame_ = nullptr;
    QToolButton* play_ = nullptr;
    QToolButton* stop_ = nullptr;
    QToolButton* nextFrame_ = nullptr;
    QToolButton* prevItem_ = nullptr;
    QToolButton* nextItem_ = nullptr;
    QToolButton* mute_ = nullptr;
    QToolButton* speed_ = nullptr;
    QToolButton* resolution_ = nullptr;
    QToolButton* fullscreen_ = nullptr;
    QToolButton* playlist_ = nullptr;
    QToolButton* pip_ = nullptr;
    QToolButton* more_ = nullptr;
    QSlider* volume_ = nullptr;
    QLabel* timeCurrent_ = nullptr;
    QLabel* timeTotal_ = nullptr;
    QMenu* moreMenu_ = nullptr;
    QMenu* speedMenu_ = nullptr;
    // 「⋯」菜单里的倍速子菜单：与按钮用的 speedMenu_ 内容一致但各自独立，
    // 避免一个 QMenu 同时被当子菜单与独立弹出菜单使用（父菜单切换会破坏弹窗定位）。
    QMenu* moreSpeedMenu_ = nullptr;
    QVBoxLayout* root_ = nullptr;
    QHBoxLayout* row2_ = nullptr;
    // 布局里的三处显式间隔（组间 14px / 工具组 6px×3），压缩模式下要跟着收。
    QSpacerItem* leftGroupGap_ = nullptr;
    QSpacerItem* speedGap_ = nullptr;
    QSpacerItem* badgeGap_ = nullptr;
    QSpacerItem* fullscreenGap_ = nullptr;
    // 「⋯」菜单里按需显示的补齐入口（窄模式隐藏掉的功能在这里补回）。
    QAction* menuPrevFrame_ = nullptr;
    QAction* menuNextFrame_ = nullptr;
    QAction* menuSpeedSub_ = nullptr;
    QAction* menuVolumeSub_ = nullptr;
    QAction* menuResolution_ = nullptr;
    QAction* menuPip_ = nullptr;
    QAction* menuPlaylist_ = nullptr;

    bool playing_ = false;
    bool mediaLoaded_ = false;   // 是否已载入媒体（决定停止键是否可点）
    bool fullscreenState_ = false;
    bool listVisible_ = true;
    bool pipState_ = false;
    bool compact_ = false;
    bool muted_ = false;
    int volumeValue_ = 100;
    double speedValue_ = 1.0;
    // 0.7.0：降级级别与外部告知的可用宽度（0=用自身 width()）。
    int narrowLevel_ = 0;
    bool tightSizes_ = false;
    bool compactApplied_ = false;
    // 重入保护：applyResponsiveLayout 会改子控件可见性与尺寸，
    // 这些改动会让布局重新请求尺寸，进而再次触发 resizeEvent。
    bool applyingLayout_ = false;
    int availableWidth_ = 0;
    Callbacks callbacks_;
};

}  // namespace xc::ui
