#pragma once

#include <QString>
#include <QStringList>

#include <memory>
#include <mutex>
#include <string>

#include "xinchuang/ui/FramelessWindow.hpp"

class QDragEnterEvent;
class QDragLeaveEvent;
class QDragMoveEvent;
class QDropEvent;
class QEvent;
class QMimeData;
class QPushButton;
class QResizeEvent;
class QShowEvent;
class QSplitter;
class QTimer;
class QWidget;

namespace xc::app {
class PlaybackController;
}

namespace xc::ui {

class DirectoryBrowserWidget;
class LyricsWidget;
class PlaylistWidget;
class PlayerControlBar;
class SidePanel;
class TitleBar;
class VideoSurface;

// 主窗口（0.6.0 全自绘无边框）：
//
//   FramelessWindow（圆角 mask + 1px 内描边）
//   └─ centralWidget（margins 1）
//      ├─ TitleBar(44)                     ← 自绘标题 + 3 个窗口按钮 + 拖动
//      └─ QSplitter(H, handle 10)
//         ├─ leftColumn
//         │  ├─ VideoStage → VideoSurface（+ 中央打开按钮 / 歌词层 浮动）
//         │  └─ PlayerControlBar(112)
//         └─ SidePanel（圆角卡片：头部 + 播放列表/文件浏览）
//
// 状态提示从 QStatusBar 改为视频区左下角 toast（notify）。
class MainWindow : public FramelessWindow {
public:
    explicit MainWindow(std::unique_ptr<xc::app::PlaybackController> controller,
                        QWidget* parent = nullptr);
    ~MainWindow() override;

    void openFile(const std::string& path);

    // 由 PlaybackCallbacks 调用。这些回调来自播放器工作线程（非 QThread），
    // 因此只把数据放进互斥保护的"UI 更新信箱"，由 UI 线程的定时器统一消费，
    // 不使用跨线程 QMetaObject::invokeMethod（Qt 5.9 下对 std::thread 不可靠）。
    void onStatus(const std::string& text);
    void onPosition(double seconds);
    void onDuration(double seconds);
    // 播放结束通知（同样只置标志，由 UI 线程消费）。
    void onPlaybackEnded();
    // 实际喂给播放内核的媒体源（DAV 场景是 MKV 代理）。可能来自工作线程，
    // 因此同样只写信箱，由 UI 线程启动软件解码（xc::video）。
    void onVideoSource(const std::string& path, double positionSec);

protected:
    // 视频区中央按钮与歌词层随窗口/分隔条变化重新居中。
    void resizeEvent(QResizeEvent* event) override;
    // 首次显示时布局才完成，需要延迟一帧再定位中央按钮。
    void showEvent(QShowEvent* event) override;
    // 先交给 FramelessWindow（拖动/8 向缩放/光标），再做窗口级拖放与全屏唤出。
    bool eventFilter(QObject* watched, QEvent* event) override;

    // ---- 窗口级拖放（0.5.2 缺陷修复）----
    // 0.5.1 之前只有 PlaylistWidget 接受拖放，把视频拖到画面区/控制条/状态栏
    // 时 Qt 找不到接受拖放的控件，事件被静默丢弃（界面毫无反应）。
    // 这里让主窗口本身成为拖放目标：Qt 的 findDnDTarget 会从鼠标下的子控件
    // 逐级上溯到最近的 acceptDrops() 祖先，因此画面区(VideoSurface)、控制条、
    // 侧栏上的拖放都会落到这四个回调里；播放列表自己接受拖放，仍走自己的路径
    // （最终也汇聚到 handleDroppedPaths，不会出现两套播放逻辑）。
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    // 一次拖放内容的检查结果（只做分类，不做副作用）。
    struct DropPayload {
        // 可播放的本地媒体文件（保持拖入顺序，目录展开项就地插入，已去重）。
        QStringList media;
        // 非本地 URL（http/ftp 等）数量：不下载，只提示。
        int nonLocalCount{0};
        // 本地但非媒体文件（以及空目录）数量。
        int unsupportedCount{0};
        // 目录数量：目录只展开本层媒体文件，不做递归。
        int dirCount{0};
    };

    void buildUi();
    void wireCallbacks();
    void wireControlBar();

    // 按路径分类：目录展开本层媒体文件，非媒体/不存在计入 unsupportedCount。
    DropPayload inspectPaths(const QStringList& rawPaths) const;
    // 从拖放 MIME 数据里取出本地路径再分类（非本地 URL 计入 nonLocalCount）。
    DropPayload inspectDropMime(const QMimeData* mime) const;
    // 拖放统一落点：入列 + 播第一个，全部复用既有 openFile/playMedia 路径。
    bool handleDroppedPaths(const QStringList& rawPaths, int nonLocalCount = 0);
    // 拖入过程中在视频区叠加提示（松开以播放 / 内容不可播放）。
    void updateDropHint(const DropPayload& payload);
    void clearDropHint();
    void reportUnplayableDrop(const DropPayload& payload);

    void openFilesDialog();
    void activateFile(const QString& path);
    void playMedia(const QString& path);
    void setPlaying(bool playing);
    void toggleRightList();
    void toggleMiniMode();
    void applyMiniModeLayout(bool on);
    void positionCenterOpenButton();
    void updateCenterOpenButton();
    // 0.7.0：排一次「延迟校正」——布局在事件回调之后才定稿，
    // 0ms（下一事件循环）+ 50ms（splitter/侧栏动画收尾）各补一次居中。
    void scheduleCenterOpenButtonReposition();
    // 上一帧 / 下一帧：暂停 + 按 1/fps 精确 seek（0.7.0 起入口在「⋯」菜单里）。
    void stepFrame(int direction);
    // 0.7.0：快退 / 快进（相对 seek ±10 秒，clamp 到 [0, duration]）+ toast。
    void seekBySeconds(double delta);
    // 0.7.0：播放列表删除通知的落点。删掉正在播放的条目时走既有停止路径，
    // 清空画面与当前媒体，并刷新中央按钮（不留下悬空的播放状态）。
    void handlePlaylistItemsRemoved(const QStringList& removedPaths);
    void playPrevItem();
    void playNextItem();
    void updateResolutionBadge();
    void maybeAskDefaultPlayer();
    void maybeAskDefaultMusicPlayer();
    void loadLyricsFor(const QString& mediaPath);
    void takeSnapshot();
    void batchExtract();
    void stopPlayback();
    // 状态提示统一出口（视频区左下角 toast；XC_UI_LOG_STATUS=1 时同时写 stderr）。
    void notify(const QString& text);
    // 用最近一次的位置/时长刷新控制条与歌词（仅在 UI 线程调用）。
    void updateControlBar();
    // 消费跨线程 UI 更新信箱，并主动轮询播放内核（仅在 UI 线程定时器里调用）。
    void flushPendingUiUpdates();
    // 按媒体源启动 / 停止软件视频解码（仅 UI 线程调用）。
    void applyVideoSource(const std::string& path, double positionSec);

    QWidget* centralWidget_{nullptr};
    TitleBar* titleBar_{nullptr};
    QSplitter* splitter_{nullptr};
    QWidget* leftColumn_{nullptr};
    QWidget* stage_{nullptr};
    VideoSurface* surface_{nullptr};
    QPushButton* centerOpenButton_{nullptr};
    LyricsWidget* lyricsWidget_{nullptr};
    SidePanel* sidePanel_{nullptr};
    PlaylistWidget* playlistWidget_{nullptr};
    DirectoryBrowserWidget* directoryBrowser_{nullptr};
    PlayerControlBar* controlBar_{nullptr};
    QTimer* controlBarHideTimer_{nullptr};
    QTimer* fullscreenMouseTimer_{nullptr};
    // 控制条时间刷新定时器：在 UI 线程主动拉取播放位置/时长，
    // 不依赖播放线程的跨线程回调（后者在部分 Qt 5.9 组合下不刷新）。
    QTimer* positionTimer_{nullptr};
    std::unique_ptr<xc::app::PlaybackController> controller_;
    double positionSec_{0.0};
    double durationSec_{0.0};
    // 跨线程 UI 更新信箱（写入方为播放器工作线程，读取方为 UI 线程定时器）。
    std::mutex uiStateMutex_;
    double pendingPositionSec_{0.0};
    double pendingDurationSec_{0.0};
    bool pendingPositionValid_{false};
    bool pendingDurationValid_{false};
    bool pendingPlaybackEnded_{false};
    bool pendingStatusValid_{false};
    QString pendingStatus_;
    // 待应用的媒体源（"有更新"与取值分开存，空串表示音频/无视频）。
    bool pendingVideoSourceValid_{false};
    std::string pendingVideoSource_;
    double pendingVideoSourcePosition_{0.0};
    bool playing_{false};
    bool listVisible_{true};
    bool miniMode_{false};
    bool muted_{false};
    QString resolutionText_;
    QString currentMediaPath_;
};

}  // namespace xc::ui
