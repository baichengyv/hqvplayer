#pragma once

#include <QElapsedTimer>
#include <QString>
#include <QWidget>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "xinchuang/video/VideoFrame.hpp"

class QDragEnterEvent;
class QDragLeaveEvent;
class QDragMoveEvent;
class QDropEvent;
class QEvent;
class QPaintEvent;
class QPainter;
class QTimer;

namespace xc::video {
class SoftwareVideoDecoder;
}

namespace xc::ui {

// 视频渲染窗口。
//
// 0.5.0 起改为"软件渲染"：麒麟 kare 兼容容器里没有任何可用 GL/EGL，
// 包内 libmpv 只编进了 opengl 一种 vo，让 mpv 自己出画会直接打断 X 连接
// 导致进程 fatal 退出。因此：
//   * mpv 侧只负责音频 + 时钟 + seek（vo=null、vid=no）；
//   * 视频由随包 ffmpeg 解码成裸 rgb32 帧（xc::video::SoftwareVideoDecoder）；
//   * 本控件用 QPainter 光栅绘制（保持宽高比居中），完全不碰 OpenGL。
//
// 同步：以播放内核的 time-pos 为主时钟（无音轨时回退到墙钟），
// 渲染定时器按 ~15ms 节拍取"目标时间之前最新的一帧"，落后超过 300ms 直接丢帧。
class VideoSurface : public QWidget {
public:
    // 主时钟来源：Mpv = 播放内核 time-pos（音频时钟）；Wall = 本地墙钟。
    enum class ClockMode { Mpv = 0, Wall = 1 };

    explicit VideoSurface(QWidget* parent = nullptr);
    ~VideoSurface() override;

    // 兼容旧接口（mpv vo 兜底后端仍用它嵌入原生窗口）。
    std::uintptr_t windowHandleValue() const;

    // ---- 依赖注入（全部在 UI 线程调用）----
    void setFfmpegPath(const std::string& path);
    // 帧尺寸：来自 mpv 的 width/height；返回 (0,0) 表示内核尚未就绪。
    void setDimsProvider(std::function<QSize()> provider);
    // 标称帧率：来自 mpv 的 container-fps。
    void setFpsProvider(std::function<double()> provider);
    // 主时钟取值：来自播放内核 time-pos，返回负值表示无效。
    void setClockProvider(std::function<double()> provider);
    void setClockMode(ClockMode mode);

    // ---- 播放控制（由 MainWindow 转发）----
    // 开始/切换媒体：path 必须是播放内核真正在建播放的文件
    // （DAV 场景是重封装后的 MKV 代理）。startSec 为起播位置。
    void setMedia(const std::string& path, double startSec);
    // 停止解码并清空画面（音频播放 / 停止播放时调用）。
    void clearMedia();
    void setPaused(bool paused);
    void setSpeed(double speed);
    void seekTo(double sec);

    bool hasActiveMedia() const { return !mediaPath_.empty(); }
    // 当前是否有帧可画（自测与状态栏用）。
    bool hasFrame() const { return currentFrame_.isValid(); }
    // 最近一次解码失败原因（为空表示正常）。
    std::string decoderError() const;

    // ---- 拖入反馈层（0.5.2）----
    // 非空文本即在画面之上叠加"半透明遮罩 + 高亮边框 + 居中提示"；
    // 传空串等价于 clearDropHint()。纯 QPainter 光栅绘制，不碰 OpenGL。
    // 由 MainWindow 的 dragEnter/dragMove 设置、dragLeave/drop 清除。
    void setDropHint(const QString& text);
    void clearDropHint();
    bool hasDropHint() const { return !dropHintText_.isEmpty(); }

    // ---- 状态提示浮层（0.6.0：替代 0.5.x 的 QStatusBar）----
    // 画在视频区左下角的圆角药丸里，自动消失；不遮挡任何控件、不参与布局。
    void showToast(const QString& text, int timeoutMs = 4000);
    void clearToast();
    bool hasToast() const { return !toastText_.isEmpty(); }
    // 供 MainWindow 协调叠层互斥（中央打开按钮可见时不再叠加其它提示）。
    void setOpenButtonHintVisible(bool visible);

    // ---- 拖放转发（0.5.2）----
    // 视频区自己也接受拖放，并把事件原样转给 MainWindow 统一处理。
    // 原因：本机 QT_QPA_PLATFORMTHEME=ukui 会让每个控件都拿到独立的原生 X 窗口
    // （实测：视频区 933x591 的 X 窗口盖在客户区之上），真实拖放的 XdndEnter
    // 是发给"光标下那个 X 窗口"的，只让主窗口接受拖放并不保险 —— 视频区自己成为
    // 拖放落点后，Qt 不必再靠父链上溯，行为与用户预期一致。
    void setDropForwarder(std::function<void(QEvent*)> forwarder);

    // 实际喂给解码器的媒体源（DAV 场景是重封装后的 MKV 代理），自测留证用。
    const std::string& activeMediaPath() const { return mediaPath_; }

protected:
    void paintEvent(QPaintEvent* event) override;
    // 拖放四个回调：一律转给 MainWindow（见 setDropForwarder 的说明）。
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    // 拖入提示层：遮罩 + 高亮边框 + 居中文字，纯光栅绘制。
    void paintDropHint(QPainter* painter);
    // 左下角状态提示药丸（与拖入提示层互不干扰）。
    void paintToast(QPainter* painter);
    // 渲染节拍：取帧 + 触发重绘。
    void renderTick();
    // 尺寸/帧率就绪后启动解码器；未就绪返回 false。
    bool tryStartDecoder();
    // reason 仅用于日志定位（首帧/seek/尺寸变化/时钟回退）。
    void startDecoder(double startSec, const char* reason);
    void resetDecoder();
    // 当前主时钟时间（秒），负值表示暂不可用。
    double clockNow() const;
    // 首次启动解码时应使用的起始位置（秒）。
    double initialStartAnchor() const;
    double wallClockNow() const;
    void reanchorWallClock(double sec);

    std::string mediaPath_;
    std::string ffmpegPath_;
    std::unique_ptr<xc::video::SoftwareVideoDecoder> decoder_;
    QTimer* renderTimer_{nullptr};
    xc::video::VideoFrame currentFrame_;

    std::function<QSize()> dimsProvider_;
    std::function<double()> fpsProvider_;
    std::function<double()> clockProvider_;

    ClockMode clockMode_{ClockMode::Mpv};
    double mediaStartSec_{0.0};
    bool paused_{false};
    bool decoderStarted_{false};
    // 已到片尾：内核 time-pos 归零说明播完，此时释放解码子进程并保留最后一帧，
    // 直到换媒体 / seek 才允许再次启动解码。
    bool ended_{false};
    double speed_{1.0};

    // 墙钟：锚点 + 已走时长 × 倍速；暂停/换速/seek 时重新锚定。
    mutable QElapsedTimer wallTimer_;
    double wallAnchorSec_{0.0};

    // 已锁定的媒体参数（启动解码后不再重取，避免每帧跨线程查询内核）。
    int cachedWidth_{0};
    int cachedHeight_{0};
    double cachedFps_{0.0};

    // 主时钟跳变检测：回退超过阈值视为外部 seek，需要重启解码。
    double lastClockSec_{-1.0};
    // 解码启动失败退避（毫秒时间基准由 sessionTimer_ 提供）。
    QElapsedTimer sessionTimer_;
    qint64 lastStartAttemptMs_{-1000000};

    // 拖入提示文本：空表示不显示提示层。只由 UI 线程写入（拖放事件在 UI 线程）。
    QString dropHintText_;
    // 状态提示文本与自动消失定时器（只在 UI 线程创建与销毁）。
    QString toastText_;
    QTimer* toastTimer_{nullptr};
    bool openButtonHintVisible_{false};
    // 拖放事件转发器（由 MainWindow 注入，只在 UI 线程调用）。
    std::function<void(QEvent*)> dropForwarder_;
};

}  // namespace xc::ui
