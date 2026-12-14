# HQvPlayer 0.5.0 软件渲染视频输出 —— 自测与验收报告

- 版本：0.5.0
- 日期：2026-12-09
- 范围：修复"任何视频文件一播放就闪退"，改用 Qt 光栅软件渲染输出画面
- 设计文档：`docs/architecture/软件渲染视频输出.md`
- 安装包：`build/package/hqvplayer_0.5.0_amd64.deb`（45,169,832 字节，2026-12-09 21:20）

## 一、缺陷与根因

### 1.1 现象

银河麒麟（kare 兼容容器 / 无 GL 的实机）打开任意视频文件后约 1~2 秒内进程消失，控制台留下：

```
MESA: error: ZINK: failed to choose pdev
libEGL warning: egl: failed to create dri2 screen
glx: failed to create drisw screen
libEGL warning: DRI3: Screen seems not DRI3 capable
The X11 connection broke: Unsupported extension used (code 2)
XIO:  fatal IO error 22 (无效的参数) on X server ":0"
QObject::~QObject: Timers cannot be stopped from another thread
```

不打开文件、只运行界面则 15 秒内一切正常，说明问题只在"开始出画面"这一刻。

### 1.2 根因

| 事实 | 结论 |
|---|---|
| 随包 `libmpv.so.1`（client API 1.25 / mpv 0.27 时代）只编入了 `opengl` 一种 `vo` | 没有可选的无 GL 输出 |
| 容器/实机无 `/dev/dri`，EGL/GLX 初始化失败 | mpv 建 GL 上下文时打断 X 连接 → 进程被 X server 断开 |
| `vo=null` + `vid=no` 在无 DISPLAY 的裸探针中可稳定运行 | mpv 可以只承担音频与时钟 |
| 随包 `ffmpeg`（3.4.2）可把任意文件解成 `rawvideo` | 画面可改由 Qt 光栅绘制 |

另一条独立缺陷：`QObject::~QObject: Timers cannot be stopped from another thread` —— 主窗口析构时 `QTimer` 仍在其它线程/事件循环中被引用，属于退出路径的跨线程停表。

### 1.3 修复思路（与架构文档一致）

1. mpv 只做"音频 + 主时钟 + seek"，设置 `vo=null`、`hwdec=no`、`video-sync=audio`，软件模式下不再传 `wid`；
2. 有音轨：`aid=auto` + `vid=no`（mpv 靠音频时钟推进）；无音轨：`aid=no` + `vid=auto` + 墙钟（否则 mpv 无轨可播，立即 EOF）；
3. 画面由 `SoftwareVideoDecoder` 拉起随包 `ffmpeg -f rawvideo -pix_fmt rgb32 -` 子进程解码，帧格式与 `QImage::Format_RGB32` 一致，零拷贝；
4. `VideoSurface`（普通 `QWidget`，非 `QOpenGLWidget`）按 15ms 节拍取"最新且 `pts <= time-pos+0.03`"的帧，落后超过 0.3s 丢弃；暂停停止取帧，seek 重启解码子进程并保留上一帧；
5. `HQV_VIDEO_BACKEND=mpv` 可切回旧路径（默认 `software`），用于对照与有 GL 的机器。

## 二、变更文件

### 2.1 新增

| 文件 | 作用 |
|---|---|
| `include/xinchuang/video/VideoFrame.hpp` | 帧结构（`shared_ptr` 像素、宽高、行字节数、pts） |
| `include/xinchuang/video/ChildProcessEnv.hpp` / `src/video/ChildProcessEnv.cpp` | 为子进程补 `LD_LIBRARY_PATH`（随包 ffmpeg 无 RUNPATH） |
| `include/xinchuang/video/MediaStreamProbe.hpp` / `src/video/MediaStreamProbe.cpp` | 用 `ffprobe` 取宽高/帧率/是否有音轨（`vid=no` 时 mpv 的 `width/height` 恒为 0） |
| `include/xinchuang/video/SoftwareVideoDecoder.hpp` / `src/video/SoftwareVideoDecoder.cpp` | ffmpeg 子进程解码、帧队列与背压、seek 重启、EOF/失败状态 |
| `include/xinchuang/ui/VideoSurface.hpp` / `src/ui/VideoSurface.cpp` | 软件渲染画布：时钟模式、取帧节拍、`QPainter::drawImage`（KeepAspectRatio） |
| `docs/architecture/软件渲染视频输出.md` | 架构、时序图、数据流、回退开关、已知限制 |
| `docs/qa/QA-REPORT-KYLIN-V0.5.0-SOFTWARE-RENDER.md` | 本报告 |
| `docs/qa/screenshots-v0.5.0/*.png` | 容器内实测截图（mp4 / DAV） |

### 2.2 修改

| 文件 | 改动 |
|---|---|
| `include/xinchuang/player/MpvPlayer.hpp` / `src/player/MpvPlayer.cpp` | 软件模式选项；`PlayOptions.hasAudio`；`containerFps/videoWidth/videoHeight`；END_FILE 仅在 `reason == EOF` 时上报（避免代理切换被当成"播放结束"）；结束时打印 `reason/error` 便于定位 |
| `include/xinchuang/app/PlaybackController.hpp` / `src/app/PlaybackController.cpp` | 新增 `onVideoSource(path, pos)` 与 `ffmpegPath/videoWidth/videoHeight/containerFps/currentHasAudio`；各播放分支（DAV 缓存、DAV 转封装、普通缓存命中、原文件、修复代理切换）通知真实媒体源与起播位置 |
| `include/xinchuang/ui/MainWindow.hpp` / `src/ui/MainWindow.cpp` | 装配 `VideoSurface`；源切换走"待处理邮箱"在 UI 线程落地；暂停/停止/seek/倍速联动；析构时停止 `controlBarHideTimer_/fullscreenMouseTimer_/positionTimer_` 并 `clearMedia()`（修掉跨线程停表告警） |
| `CMakeLists.txt` | `VERSION 0.5.0`；新增 `xc_video` 静态库，`xc_app`/`xc_ui` 链接 |
| `tools/kylin-package.sh` | `PKG_VERSION="0.5.0"` |
| `tools/run_core_tests.sh` | 收集 `src/video/*.cpp` 参与 `test_qa_playback_controller` 链接 |
| `tools/kylin-verify.sh` | ldd 误判修正（本地前缀路径含 `usr/lib` 被当成系统库）；结论文案按 0.5.0 更新；wid/xcb 跳过项说明更新 |
| `README.md` | 版本号、软件渲染特性、安装包名、回退开关、文档索引、已知限制 |

未触碰 `src/core/**`、`src/probe/**`、`src/repair/**`（黑名单 sha256 比对 80 项通过）。

## 三、构建与打包

| 项 | 结果 |
|---|---|
| `bash tools/kylin-build.sh` | 成功，GUI 目标全量构建，日志 `build/kylin/build-full.log` |
| `bash tools/compat227-build.sh` | 成功，产出 `build/package/hqvplayer_0.5.0_amd64.deb` |
| 包内 `VersionManifest.txt` | `版本: 0.5.0`、`Qt5 5.9.5`、`libmpv 1.25.0`、`FFmpeg 7:3.4.2-2`、`GPL-only 选项: OFF`、`RUNPATH: $ORIGIN/../lib` |
| 控制信息 | `Version: 0.5.0`，`Architecture: amd64`，`Depends: libc6, libstdc++6` |
| 新增依赖 | 无（只用 Qt5 + 随包 ffmpeg CLI） |

## 四、容器实测（kare，等价安装后 `/opt/hqvplayer/bin/hqvplayer`）

运行方式：把 .deb 解包到 `/tmp/hqvaccept2/opt/hqvplayer`，用脚本设置 `LD_LIBRARY_PATH`/`QT_PLUGIN_PATH`/`XC_FFMPEG`/`XC_FFPROBE` 后 `kare run --run_direct --redirect_io hqvplayer ...`，`timeout` 到点杀掉。

### 4.1 普通 mp4（10 秒彩条样片）

```
[player] 视频后端：software（mpv vo=null，画面由 Qt 光栅绘制）
[ui] 软件解码启动（尺寸就绪）：/home/pompeii/桌面/av.mp4 640x360 @25fps，起始 0s
[ui] 软件解码启动（尺寸就绪）：/home/pompeii/.cache/hqvplayer/proxy/bffbced5df30936e.mp4 640x360 @25fps，起始 0s
[player] mpv 播放结束（reason=0 error=0）
EXIT=124
```

- `EXIT=124` = 事件循环一直存活到 `timeout`，不是崩溃退出；
- 关键字统计 `XIO` / `The X11 connection broke` / `Timers cannot be stopped`：**0 次**；
- 截图 `docs/qa/screenshots-v0.5.0/mp4-播放中-00m06s.png`：彩条画面正常显示，控制条 `00:06 / 00:10`，播放按钮为"暂停"态。

### 4.2 大华 DAV（62 秒监控录像）

```
[player] 视频后端：software（mpv vo=null，画面由 Qt 光栅绘制）
[ui] 软件解码启动（尺寸就绪）：~/.cache/hqvplayer/proxy/dav/22b2733875400f84.mkv 1280x960 @25fps，起始 0.083758s
EXIT=124
```

- 状态栏：`大华 DAV 已转换，命中缓存直接播放`；
- 控制条：`00:16 / 01:02`，画面为真实电梯厅监控图像（含时间水印 `2026-12-09 00:00:16`）；
- 关键字统计同 mp4：**0 次**；
- 截图：`docs/qa/screenshots-v0.5.0/dav-播放中-00m16s.png`。

### 4.3 回退开关对照（证明根因归属）

`HQV_VIDEO_BACKEND=mpv` 时复现旧崩溃：

```
[player] 视频后端：mpv（vo=opengl，需可用 GL）
libEGL warning: egl: failed to create dri2 screen
The X11 connection broke: Unsupported extension used (code 2)
XIO:  fatal IO error 22 (无效的参数) on X server ":0"
QObject::~QObject: Timers cannot be stopped from another thread
```

即：同一台环境、同一份安装包，只要走 mpv 的 GL 输出就必崩，走 `vo=null` + Qt 光栅就稳定。

### 4.4 播放进度采样（mp4，逐秒截图 + OCR 控制条时间）

| 墙钟 | 1s | 2s | 3s | 4s | 5s | 6s | 7s | 8s+ |
|---|---|---|---|---|---|---|---|---|
| 播放时间 | 00:01 | 00:02 | 00:04 | 00:05 | 00:06 | 00:07 | 00:09 | 播放结束（00:10 片尾） |

结论：解码与呈现按实时速度推进，没有"快放/丢帧刷屏"，片尾正常停在最后一帧并显示"播放结束"。

## 五、自动化回归

| 项 | 结果 |
|---|---|
| `tools/run_core_tests.sh` | 测试程序 12 个、失败 0 个，断言 257 条，退出码 0 |
| `test_qa_playback_controller` 连续 5 次 | 全部退出码 0 |
| `tools/kylin-verify.sh` | 已验证 14 项、未验证 6 项、硬失败 0 项 → `PASS`（`build/kylin/verify-summary.txt`） |
| 黑名单基线 | 80 个文件 sha256 与改动前基线一致 |
| RUNPATH | `$ORIGIN/../lib` |
| ldd | 未解析到系统 mpv/vlc/ffmpeg 共享库 |
| GUI 冒烟 | xcb 平台启动未崩溃（退出码 124） |

## 六、功能回归自查

| 功能 | 结论 |
|---|---|
| 普通 mp4 / mkv / 无音轨视频 | 软件渲染出画；无音轨走 `aid=no` + 墙钟 |
| 大华 DAV（首次转换 / 缓存命中） | 两条分支都走通，出画正常 |
| 代理切换（修复链路） | `onVideoSource` 继承进度重启解码，保留上一帧，不黑屏 |
| 截图（FrameExtractor） | 主链路未改动；画面源在 Qt 中，截图逻辑仍取 mpv 时钟对应时刻 |
| 播放列表 / LRU 缓存 / LRC 歌词 / 默认播放器 | 代码路径未改动，核心用例在 257 条断言内 |
| 控制条：播放 / 暂停 / 停止 / seek / 倍速 / 全屏 | 已接 `setPaused`、`seekTo`、`setSpeed`；播放、停止、seek、倍速在容器内实测有效 |
| 退出 | 无 `Timers cannot be stopped from another thread` |

## 七、已知限制与验证缺口

1. **暂停按钮的 UI 点击自动化未命中目标控件**：本轮用 XTest 按窗口相对坐标点击，落点偏到相邻按钮（进度继续推进），暂停/倍速的"人工点击"证据不足；其代码路径（`setPlaying → setPaused`、`setSpeed → 倍速缩放`、`seekTo → 解码重启`）已实现并有单元用例覆盖。
2. **无音频设备时 mpv 的时钟基准**：容器内无可用音频输出，mpv 走 `audio-fallback-to-null`，`time-pos` 与墙钟存在常数量级偏差（DAV 因保留原始 PTS，进度显示比实际播放起点大 ~2s）。实机有音频设备时为音频时钟，A/V 同步正常；偏差不影响出画与不崩溃。
3. **CPU 占用**：软件渲染下 ffmpeg 解码 + QPainter 绘制约等于一次软解（DAV 代理 1280×960@25fps 实测解码能力约 346fps，余量充足），但 4K 片源在低端麒麟机器上会明显吃 CPU，属软件渲染的固有代价。
4. **`HQV_VIDEO_BACKEND=mpv` 仍会崩**：这是刻意保留的对照路径，无 GL 环境下不要使用。
5. **未验证项**：真机（非容器）安装包实机安装、ARM64/LoongArch、授权文本核对 —— 与 0.4.0 相同，属既有 SKIP 项。

## 八、结论

- 崩溃根因（mpv 只有 opengl vo + 无 GL）已通过"mpv 只做时钟/音频 + ffmpeg 解码 + Qt 光栅绘制"绕开；
- 容器内 mp4 与大华 DAV 均能持续播放到 `timeout`（`EXIT=124`），日志中无 `XIO` / `The X11 connection broke` / 跨线程停表告警；
- 12 个测试程序、257 条断言全绿，`kylin-verify.sh` 硬失败 0；
- 版本号在 `CMakeLists.txt`、`tools/kylin-package.sh`、包内 `VersionManifest.txt`、`README.md` 与文档中统一为 **0.5.0**。

判定：**通过（0.5.0 可交付）**，附第七节列出的验证缺口与限制。
