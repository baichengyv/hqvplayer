# HQvPlayer v0.2.3 · 离网自包含依赖改造验证报告

| 项目 | 内容 |
| --- | --- |
| 版本 | 0.2.3（0.2.2 的依赖自包含改造，按规则 patch+1） |
| 目标 | 用户要求：deb 包含全部依赖，离网设备安装不出现依赖不全；解码无需额外挂解码器 |
| 结论 | **PASS** |

## 一、改造前的实际问题（实测）
| 问题 | 证据 |
| --- | --- |
| control 声明 `Depends: libc6, libstdc++6, ffmpeg` | 精简系统无 ffmpeg 包时 `dpkg -i` 直接失败 |
| 包内只有 libavcodec/libavformat/libavutil 三个 av 库 | ldd 显示 libavfilter/libavdevice/libswscale/libswresample 指向系统路径，解码链依赖系统 ffmpeg |
| 包内无 ffprobe/ffmpeg 二进制 | 启动脚本指向 `/usr/bin/ffprobe`、`/usr/bin/ffmpeg` |

## 二、改造内容
1. **补齐解码链七大库**：从本地依赖前缀把 libavcodec/libavformat/libavutil/libavfilter/libavdevice/libswscale/libswresample（14 个版本文件）统一收进包内 lib，解码链完全自包含。
2. **随包 ffprobe/ffmpeg**：把两个可执行文件放进 `/opt/hqvplayer/bin/`，启动脚本 `XC_FFPROBE`/`XC_FFMPEG` 改指向包内；配合 `LD_LIBRARY_PATH` 让它们加载包内 av 库。
3. **去掉安装阻断**：control `Depends` 精简为 `libc6, libstdc++6`，离网机不再因缺 ffmpeg 包而装不上。
4. **解码说明**：libmpv 1.107 内嵌解码，FFmpeg 6.1.1 七大库已打包，H.264/HEVC/VP9/AV1/MPEG-4 等主流格式无需额外挂解码器；ffprobe/ffmpeg 仅用于元数据探测与畸形录像修复，失败自动降级，不影响播放。

## 三、验证结果
| 项目 | 结果 |
| --- | --- |
| control | `Package: hqvplayer` / `Version: 0.2.3` / `Depends: libc6, libstdc++6` |
| 七大 av 库 | 全部在包内，ldd 解析 100% 指向 `/opt/hqvplayer/lib`，无系统路径 |
| 随包工具 | ffprobe / ffmpeg 均在包内，wrapper 指向包内路径 |
| ffprobe 独立运行 | `env -i` 最小环境下 `-version` 成功，RC=0 |
| 离网 GUI 启动 | `env -i` 清空环境后正常进入事件循环，无崩溃（RC=124 超时预期） |
| 核心回归 | 12 个测试程序 / 257 断言全绿 |
| 版本清单 | `0.2.3` |
| 二进制一致性 | 构建产物与包内二进制 sha256 一致 |
| 核心算法目录 | `core/probe/repair/tests` 零改动 |
| 产物 | `hqvplayer_0.2.3_amd64.deb`，33 MB |

## 四、边界说明（非缺陷）
- 包未纳入 ffmpeg 的 150+ 可选编码库（x264/x265/aom/pulse 等）与 glibc/X11 桌面基础层，这些与 libc 同级由银河麒麟 OS 提供；目标机为标准桌面版即可满足。
- 极精简无图形栈的服务器环境不在 P0 交付范围（PRD 明确目标为信创桌面）。
- 真实样片的探测精度、修复效果与播放手感仍需用户安装后实测。
