#include "xinchuang/ui/VideoSurface.hpp"

#include <QColor>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QImage>
#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QSize>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <utility>

#include "xinchuang/video/SoftwareVideoDecoder.hpp"
#include "xinchuang/ui/Theme.hpp"

namespace xc::ui {
namespace {

// 渲染节拍：约 66Hz。取帧是按"目标时间"来的，节拍比帧率略快即可。
constexpr int kRenderIntervalMs = 15;
// 允许提前上屏的时间窗：抵消定时器抖动，避免永远差半帧。
constexpr double kFrameLookaheadSec = 0.03;
// 落后超过该值的帧按"陈旧"计入丢帧统计（画面仍用最新可达帧）。
constexpr double kMaxStaleSec = 0.30;
// 主时钟回退超过该值视为外部 seek（内核 seek / 代理切换 / 重新加载）。
constexpr double kClockJumpBackSec = 1.5;
// 墙钟与内核时钟偏差过大时以内核为准（长期漂移校正）。
constexpr double kWallClockDriftSec = 0.50;
// 解码队列上限：太深会让 seek 后残留旧帧，太浅容易抖动。
constexpr std::size_t kDecoderQueueFrames = 6;
// 队列内存预算：4K 一帧 33MB，按帧数无上限会吃掉数百 MB，这里按字节再压一次。
constexpr std::size_t kQueueMemoryBudgetBytes = 64ULL * 1024ULL * 1024ULL;
constexpr std::size_t kMinQueueFrames = 2;
// 解码启动失败后的退避时间。
constexpr qint64 kStartRetryBackoffMs = 1000;
constexpr double kDefaultFps = 25.0;

}  // namespace

VideoSurface::VideoSurface(QWidget* parent) : QWidget(parent) {
    setAutoFillBackground(false);
    // 0.7.0：从 640×360 降到 320×180。
    // 0.6.x 的 640×360 是"视频区最小尺寸"，但它经由 stage → leftColumn → splitter
    // 逐级上溯成整窗的最小宽度：640（视频）+ 10（分隔条）+ 240（侧栏最小宽度）
    // ≈ 890，于是 FramelessWindow 声明的 640 最小宽度根本缩不进去
    // （用户反馈「缩小后功能键挤在一块」—— 窗口被撑住，控制栏却没按窄宽度降级）。
    // 320×180 仍是一个可辨认的 16:9 画面，且 320+10+240=570 < 640，
    // 窗口可以真正缩到 640，控制栏的分级降级才有意义。
    setMinimumSize(320, 180);
    // 纯光栅控件：显式关闭可能触发 GL 的任何属性，保持"绝不碰 OpenGL"。
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    // 视频区自身也作为拖放落点：本机 ukui 平台主题会给每个控件单独的原生 X 窗口，
    // 真实拖放的 XdndEnter 发往"光标下的那个 X 窗口"，因此视频区必须自己接受拖放，
    // 再把事件转给 MainWindow 统一处理（详见 setDropForwarder 的注释）。
    setAcceptDrops(true);
    sessionTimer_.start();

    renderTimer_ = new QTimer(this);
    renderTimer_->setInterval(kRenderIntervalMs);
    connect(renderTimer_, &QTimer::timeout, this, [this]() { renderTick(); });

    // 状态提示浮层：单次定时器，到点自动清除（只在 UI 线程操作）。
    toastTimer_ = new QTimer(this);
    toastTimer_->setSingleShot(true);
    connect(toastTimer_, &QTimer::timeout, this, [this]() { clearToast(); });
}

VideoSurface::~VideoSurface() {
    if (renderTimer_ != nullptr) {
        renderTimer_->stop();
    }
    if (toastTimer_ != nullptr) {
        toastTimer_->stop();
    }
    resetDecoder();
}

std::uintptr_t VideoSurface::windowHandleValue() const {
    return static_cast<std::uintptr_t>(winId());
}

void VideoSurface::setFfmpegPath(const std::string& path) { ffmpegPath_ = path; }

void VideoSurface::setDimsProvider(std::function<QSize()> provider) {
    dimsProvider_ = std::move(provider);
}

void VideoSurface::setFpsProvider(std::function<double()> provider) {
    fpsProvider_ = std::move(provider);
}

void VideoSurface::setClockProvider(std::function<double()> provider) {
    clockProvider_ = std::move(provider);
}

void VideoSurface::setClockMode(ClockMode mode) {
    if (clockMode_ == mode) {
        return;
    }
    clockMode_ = mode;
    // 切换时钟源按"当前时间"重新锚定，避免跳变造成一帧卡顿。
    const double now = clockNow();
    reanchorWallClock(now >= 0.0 ? now : mediaStartSec_);
    lastClockSec_ = -1.0;
}

void VideoSurface::setMedia(const std::string& path, double startSec) {
    if (path.empty()) {
        clearMedia();
        return;
    }
    if (path == mediaPath_ && decoderStarted_) {
        // 同一媒体重复通知（例如尺寸自愈与代理切换交错到达）：不重启解码子进程，
        // 只校准起播位置，避免无意义的解码重启造成闪帧。
        if (startSec > 0.0) {
            mediaStartSec_ = startSec;
        }
        return;
    }
    mediaPath_ = path;
    mediaStartSec_ = startSec > 0.0 ? startSec : 0.0;
    decoderStarted_ = false;
    ended_ = false;
    resetDecoder();
    cachedWidth_ = 0;
    cachedHeight_ = 0;
    cachedFps_ = 0.0;
    lastClockSec_ = -1.0;
    lastStartAttemptMs_ = -1000000;
    reanchorWallClock(mediaStartSec_);
    if (renderTimer_ != nullptr && !renderTimer_->isActive()) {
        renderTimer_->start();
    }
    // 刻意保留当前帧：seek / 代理切换 / 换文件时避免黑屏闪烁。
}

void VideoSurface::clearMedia() {
    mediaPath_.clear();
    decoderStarted_ = false;
    ended_ = false;
    resetDecoder();
    currentFrame_ = xc::video::VideoFrame();
    cachedWidth_ = 0;
    cachedHeight_ = 0;
    cachedFps_ = 0.0;
    lastClockSec_ = -1.0;
    if (renderTimer_ != nullptr) {
        renderTimer_->stop();
    }
    update();
}

void VideoSurface::setPaused(bool paused) {
    if (paused_ == paused) {
        return;
    }
    if (paused) {
        // 冻结墙钟：把已走时长结算进锚点。
        wallAnchorSec_ = wallClockNow();
        wallTimer_.invalidate();
    } else {
        wallTimer_.start();
    }
    paused_ = paused;
}

void VideoSurface::setSpeed(double speed) {
    const double clamped = speed < 0.1 ? 0.1 : (speed > 8.0 ? 8.0 : speed);
    if (std::fabs(clamped - speed_) < 1e-6) {
        return;
    }
    // 换速前把墙钟按旧倍速结算，再以新倍速继续。
    wallAnchorSec_ = wallClockNow();
    speed_ = clamped;
    if (paused_) {
        wallTimer_.invalidate();
    } else {
        wallTimer_.start();
    }
}

void VideoSurface::seekTo(double sec) {
    const double target = sec > 0.0 ? sec : 0.0;
    mediaStartSec_ = target;
    ended_ = false;
    reanchorWallClock(target);
    lastClockSec_ = -1.0;
    if (mediaPath_.empty()) {
        return;
    }
    // 解码子进程从新位置重启；重启期间继续显示最后一帧。
    startDecoder(target, "seek");
}

void VideoSurface::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event);
    QPainter painter(this);
    painter.fillRect(rect(), Theme::tokens().bgVideo);
    if (currentFrame_.isValid()) {
        // 像素缓冲由 currentFrame_ 持有，QImage 只做零拷贝包装，绘制期间不会失效。
        const QImage image(currentFrame_.pixels->data(), currentFrame_.width,
                           currentFrame_.height, currentFrame_.bytesPerLine,
                           QImage::Format_RGB32);
        if (!image.isNull() && !size().isEmpty()) {
            const QSize targetSize = image.size().scaled(size(), Qt::KeepAspectRatio);
            if (!targetSize.isEmpty()) {
                const QRect targetRect((width() - targetSize.width()) / 2,
                                       (height() - targetSize.height()) / 2,
                                       targetSize.width(), targetSize.height());
                painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
                painter.drawImage(targetRect, image);
            }
        }
    }
    // 叠层顺序必须固定，三者互不干扰、且都不遮挡视频帧本身（帧先画完）：
    //   1) 视频帧（上面）
    //   2) 拖入提示层（只在拖动经过时出现）
    //   3) 左下角状态提示药丸（4s 自动消失）
    paintDropHint(&painter);
    paintToast(&painter);
}

void VideoSurface::setDropHint(const QString& text) {
    if (dropHintText_ == text) {
        // dragMove 每个鼠标移动都会来一次，内容未变时不要重复重绘。
        return;
    }
    dropHintText_ = text;
    update();
}

void VideoSurface::clearDropHint() {
    if (dropHintText_.isEmpty()) {
        return;
    }
    dropHintText_.clear();
    update();
}

void VideoSurface::paintDropHint(QPainter* painter) {
    if (dropHintText_.isEmpty() || painter == nullptr || rect().isEmpty()) {
        return;
    }
    // 半透明遮罩压暗画面 + 2px 高亮边框 + 居中提示文字：反馈明确但不做动画。
    painter->fillRect(rect(), QColor(12, 14, 18, 176));
    QPen borderPen(QColor(122, 165, 216));
    borderPen.setWidth(3);
    painter->setPen(borderPen);
    painter->setBrush(Qt::NoBrush);
    painter->drawRect(rect().adjusted(2, 2, -3, -3));

    QFont hintFont = painter->font();
    hintFont.setPixelSize(20);
    hintFont.setBold(true);
    painter->setFont(hintFont);
    const QRect textRect = rect().adjusted(32, 32, -32, -32);
    const QRect textBound = painter->boundingRect(
        textRect, Qt::AlignCenter | Qt::TextWordWrap, dropHintText_);
    // 文字下面加一块深色圆角底板：画面可能是亮彩条，纯文字容易看不清。
    const QRect card = textBound.adjusted(-28, -20, 28, 20);
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(35, 42, 54, 232));
    painter->drawRoundedRect(card, 14, 14);
    painter->setBrush(Qt::NoBrush);
    painter->setPen(borderPen);
    painter->drawRoundedRect(card, 14, 14);
    painter->setPen(QColor(226, 233, 242));
    painter->drawText(textRect, Qt::AlignCenter | Qt::TextWordWrap, dropHintText_);
}

void VideoSurface::showToast(const QString& text, int timeoutMs) {
    if (text.isEmpty()) {
        clearToast();
        return;
    }
    toastText_ = text;
    update();
    if (toastTimer_ != nullptr) {
        if (timeoutMs > 0) {
            toastTimer_->start(timeoutMs);
        } else {
            toastTimer_->stop();
        }
    }
    // XC_UI_LOG_STATUS=1 时同时写 stderr，便于无 GUI 的回归留证。
    if (std::getenv("XC_UI_LOG_STATUS") != nullptr) {
        std::cerr << "[ui] 状态：" << text.toUtf8().constData() << std::endl;
    }
}

void VideoSurface::clearToast() {
    if (toastText_.isEmpty()) {
        return;
    }
    toastText_.clear();
    update();
}

void VideoSurface::setOpenButtonHintVisible(bool visible) {
    openButtonHintVisible_ = visible;
    if (visible && !toastText_.isEmpty()) {
        // 中央按钮与提示叠在同一区域时以按钮为准，收起提示避免重影。
        clearToast();
    }
}

void VideoSurface::paintToast(QPainter* painter) {
    if (toastText_.isEmpty() || painter == nullptr || rect().isEmpty()) {
        return;
    }
    const ThemeTokens& tokens = Theme::tokens();
    QFont toastFont = painter->font();
    toastFont.setPixelSize(12);
    painter->setFont(toastFont);
    QFontMetrics metrics(toastFont);
    const int maxWidth = std::max(120, width() - 48);
    const QString text = metrics.elidedText(toastText_, Qt::ElideMiddle, maxWidth - 24);
    const int textWidth = metrics.width(text);
    const int pillWidth = textWidth + 24;
    const int pillHeight = 28;
    const QRect pill(16, height() - pillHeight - 16, pillWidth, pillHeight);
    if (pill.top() <= 0 || pill.width() <= 0) {
        return;
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(20, 20, 22, 220));  // rgba(20,20,22,0.86)
    painter->drawRoundedRect(pill, pillHeight / 2.0, pillHeight / 2.0);
    painter->setPen(tokens.textPrimary);
    painter->drawText(pill, Qt::AlignCenter, text);
    painter->restore();
}

void VideoSurface::setDropForwarder(std::function<void(QEvent*)> forwarder) {
    dropForwarder_ = std::move(forwarder);
}
void VideoSurface::dragEnterEvent(QDragEnterEvent* event) {
    if (dropForwarder_) {
        dropForwarder_(event);
        return;
    }
    event->ignore();
}

void VideoSurface::dragMoveEvent(QDragMoveEvent* event) {
    if (dropForwarder_) {
        dropForwarder_(event);
        return;
    }
    event->ignore();
}

void VideoSurface::dragLeaveEvent(QDragLeaveEvent* event) {
    if (dropForwarder_) {
        dropForwarder_(event);
        return;
    }
    event->ignore();
}

void VideoSurface::dropEvent(QDropEvent* event) {
    if (dropForwarder_) {
        dropForwarder_(event);
        return;
    }
    event->ignore();
}

std::string VideoSurface::decoderError() const {
    if (decoder_ == nullptr) {
        return std::string();
    }
    return decoder_->lastError();
}

void VideoSurface::renderTick() {
    if (mediaPath_.empty() || ended_) {
        return;
    }

    // 尺寸自愈：内核报到新尺寸（换文件 / 换代理）后，解码器必须按新尺寸重启，
    // 否则按旧尺寸切帧会得到错位画面。
    if (dimsProvider_) {
        const QSize dims = dimsProvider_();
        if (dims.width() > 0 && dims.height() > 0 &&
            (dims.width() != cachedWidth_ || dims.height() != cachedHeight_)) {
            cachedWidth_ = dims.width();
            cachedHeight_ = dims.height();
            // 首次启动用"媒体起播位置"（代理切换需继承进度）；播放中尺寸变化
            // （内核换流）则从当前位置重解，避免跳回片头。
            const double restartAt = decoder_ == nullptr ? initialStartAnchor() : clockNow();
            startDecoder(restartAt >= 0.0 ? restartAt : 0.0,
                         decoder_ == nullptr ? "尺寸就绪" : "尺寸变化");
        }
    }

    if (!decoderStarted_ && !tryStartDecoder()) {
        return;
    }
    if (decoder_ == nullptr) {
        return;
    }

    const double now = clockNow();
    if (now < 0.0) {
        return;
    }

    // 主时钟回退（内核 seek / 代理切换 / 重新加载 / 播完归零）。
    if (lastClockSec_ >= 0.0 && now < lastClockSec_ - kClockJumpBackSec) {
        const bool reachedStart =
            now < 0.05 && lastClockSec_ > 0.5;  // 内核回到起点：通常是 EOF
        lastClockSec_ = now;
        if (reachedStart) {
            // 播完：释放解码子进程（不留僵尸 ffmpeg），保留最后一帧。
            resetDecoder();
            decoderStarted_ = false;
            ended_ = true;
            return;
        }
        if (!paused_) {
            startDecoder(now, "时钟回退");
        }
        return;
    }
    lastClockSec_ = now;

    // 暂停时停止取帧；但首帧必须取出来，否则暂停状态打开文件会一直黑屏。
    if (paused_ && currentFrame_.isValid()) {
        return;
    }

    xc::video::VideoFrame frame;
    if (decoder_->takeFrame(now + kFrameLookaheadSec, kMaxStaleSec, &frame)) {
        currentFrame_ = std::move(frame);
        update();
    }
}

bool VideoSurface::tryStartDecoder() {
    if (dimsProvider_) {
        const QSize dims = dimsProvider_();
        if (dims.width() > 0 && dims.height() > 0) {
            cachedWidth_ = dims.width();
            cachedHeight_ = dims.height();
        }
    }
    if (cachedWidth_ <= 0 || cachedHeight_ <= 0) {
        return false;  // 内核还没报到视频尺寸，等下一拍
    }
    if (cachedFps_ <= 0.0 && fpsProvider_) {
        const double fps = fpsProvider_();
        if (fps > 1.0 && fps < 240.0) {
            cachedFps_ = fps;
        }
    }
    const qint64 nowMs = sessionTimer_.elapsed();
    if (nowMs - lastStartAttemptMs_ < kStartRetryBackoffMs && !decoder_) {
        return false;  // 上一轮启动失败，退避后再试
    }
    lastStartAttemptMs_ = nowMs;
    const double startAt = initialStartAnchor();
    startDecoder(startAt >= 0.0 ? startAt : 0.0, "首帧启动");
    return decoder_ != nullptr;
}

void VideoSurface::startDecoder(double startSec, const char* reason) {
    resetDecoder();
    if (mediaPath_.empty() || cachedWidth_ <= 0 || cachedHeight_ <= 0) {
        return;
    }
    auto decoder = std::make_unique<xc::video::SoftwareVideoDecoder>();
    xc::video::DecoderConfig config;
    config.ffmpegPath =
        ffmpegPath_.empty() ? std::string("/opt/hqvplayer/bin/ffmpeg") : ffmpegPath_;
    config.mediaPath = mediaPath_;
    config.width = cachedWidth_;
    config.height = cachedHeight_;
    config.frameRate = cachedFps_ > 0.0 ? cachedFps_ : kDefaultFps;
    config.startSec = startSec > 0.0 ? startSec : 0.0;
    std::size_t queueFrames = kDecoderQueueFrames;
    const std::size_t frameBytes = static_cast<std::size_t>(cachedWidth_) *
                                   static_cast<std::size_t>(cachedHeight_) * 4U;
    if (frameBytes > 0 && kQueueMemoryBudgetBytes / frameBytes < queueFrames) {
        queueFrames = kQueueMemoryBudgetBytes / frameBytes;
        if (queueFrames < kMinQueueFrames) {
            queueFrames = kMinQueueFrames;
        }
    }
    config.maxQueuedFrames = queueFrames;
    const xc::core::Result<void> started = decoder->start(config);
    if (!started.isOk()) {
        decoderStarted_ = false;
        std::cerr << "[ui] 软件解码启动失败：" << started.message << "（" << mediaPath_
                  << "）" << std::endl;
        return;
    }
    std::cerr << "[ui] 软件解码启动（" << (reason == nullptr ? "?" : reason) << "）："
              << config.mediaPath << " " << config.width << "x" << config.height
              << " @" << config.frameRate << "fps，起始 " << config.startSec << "s"
              << std::endl;
    decoder_ = std::move(decoder);
    decoderStarted_ = true;
}

void VideoSurface::resetDecoder() {
    if (decoder_ != nullptr) {
        decoder_->stop();
        decoder_.reset();
    }
}

double VideoSurface::initialStartAnchor() const {
    // 显式给定的起播位置优先（seek / 代理切换），否则跟随内核当前位置。
    if (mediaStartSec_ > 0.0) {
        return mediaStartSec_;
    }
    const double now = clockNow();
    return now >= 0.0 ? now : 0.0;
}

double VideoSurface::wallClockNow() const {
    if (!wallTimer_.isValid()) {
        return wallAnchorSec_;
    }
    const double elapsedSec = static_cast<double>(wallTimer_.elapsed()) / 1000.0;
    return wallAnchorSec_ + elapsedSec * speed_;
}

void VideoSurface::reanchorWallClock(double sec) {
    wallAnchorSec_ = sec >= 0.0 ? sec : 0.0;
    if (paused_) {
        wallTimer_.invalidate();
    } else {
        wallTimer_.start();
    }
}

double VideoSurface::clockNow() const {
    const double wall = wallClockNow();
    double kernel = -1.0;
    if (clockProvider_) {
        kernel = clockProvider_();
    }
    if (clockMode_ == ClockMode::Wall) {
        // 无音轨 / 内核时钟不可用时以墙钟为准；若内核与墙钟偏差过大（例如
        // 内核重新加载或用户外部 seek），直接跟随内核，避免长期漂移。
        if (kernel >= 0.0 && std::fabs(kernel - wall) > kWallClockDriftSec) {
            return kernel;
        }
        return wall;
    }
    if (kernel >= 0.0) {
        return kernel;
    }
    return wall;
}

}  // namespace xc::ui
