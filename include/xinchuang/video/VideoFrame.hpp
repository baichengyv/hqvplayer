#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace xc::video {

// 软件解码出来的一帧。
// 像素为 32 位 BGRA（ffmpeg 的 rgb32 在小端机上即 BGRX），内存布局与
// QImage::Format_RGB32 完全一致，因此 UI 层可以零拷贝包成 QImage 直接绘制。
// pixels 用 shared_ptr 持有，保证"上一帧仍在绘制时"缓冲区不会被解码线程复用。
struct VideoFrame {
    std::shared_ptr<const std::vector<std::uint8_t>> pixels;
    int width{0};
    int height{0};
    int bytesPerLine{0};
    // 显示时间戳（秒，相对整段媒体起点）。
    double pts{0.0};

    bool isValid() const noexcept {
        return pixels != nullptr && width > 0 && height > 0 && bytesPerLine > 0;
    }

    std::size_t byteSize() const noexcept {
        if (!isValid()) {
            return 0;
        }
        return static_cast<std::size_t>(bytesPerLine) *
               static_cast<std::size_t>(height);
    }
};

}  // namespace xc::video
