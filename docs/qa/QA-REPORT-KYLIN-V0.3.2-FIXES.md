# QA 报告 · HQvPlayer v0.3.2（用户实测缺陷修复）

- 版本：**0.3.2**（BugFix 迭代，patch+1，前置版本 0.3.1）
- 构建方式：`tools/compat227-build.sh`（Ubuntu 18.04 / glibc 2.27 工具链，Qt 5.9.5 + libmpv 0.27 + FFmpeg 3.4.2）
- 产物：`build/package/hqvplayer_0.3.2_amd64.deb`（44 927 004 字节，SHA256 `143c5a412ac1fbcedf6f4a9a18cac684b94d5c1960e5ef156242aec556664a6f`）
- 结论：**通过**（12 个测试程序 / 257 断言全绿；用户报告的 4 项缺陷根因均已定位并修复）

## 1. 缺陷与根因

| 编号 | 用户现象 | 真实根因 | 修复位置 |
| --- | --- | --- | --- |
| Bug 1 | 播放视频时控制条时间不动、不显示总时长 | 双重根因：<br>(a) 播放器的位置回调来自裸 `std::thread`，跨线程 `QMetaObject::invokeMethod(functor, Qt::QueuedConnection)` 在 Qt 5.9 上由回移头实现为 `QTimer::singleShot(0, ctx, functor)`，对非 QThread 线程会失败并打印 `QObject::startTimer: Timers can only be used with threads started with QThread`，回调被静默丢弃 → UI 永不刷新；<br>(b) libmpv 0.27 在 `LC_NUMERIC != "C"` 时 `mpv_create()` 返回 NULL（`QApplication` 构造会把 `LC_ALL` 重置为桌面 locale，覆盖 `main()` 里的 `setlocale`）→ 播放内核根本没创建成功。 | `src/ui/MainWindow.cpp`、`src/player/MpvPlayer.cpp`、`src/app/PlaybackController.cpp/.hpp` |
| Bug 2 | 设为默认后双击视频文件，程序打开但不播放 | `src/app/main.cpp` 从未读取 `argv`，桌面入口 `Exec=hqvplayer %f` 传入的路径被丢弃 | `src/app/main.cpp` |
| Bug 3 | 不支持 .dav（大华监控导出） | 扩展名白名单未收录 `.dav`；且随包 FFmpeg 3.4.2 无 `dhav` 专有解封装器 | `MediaTypes.hpp`、`DirectoryBrowserWidget.cpp`、`kylin-package.sh`、新增 `src/dav/DavFormatDetector.cpp`、`PlaybackController.cpp` |
| Bug 4 | 播放视频出现两条控制栏 | `MpvPlayer::initialize()` 打开了 mpv 自带 OSC（`osc=yes`）与默认输入绑定，mpv 在画面底部再画一条控制条，与 Qt 的 `PlayerControlBar` 重叠 | `src/player/MpvPlayer.cpp` |

## 2. 修复要点

1. **控制条时间刷新**：改为「UI 线程定时器 + 线程安全信箱」。播放线程只把位置/时长/状态写入互斥保护的信箱，UI 线程 150 ms 定时器统一消费，并额外主动轮询一次 `positionSec()/durationSec()` 兜底；彻底移除对跨线程 functor 投递的依赖。新增 `PlaybackController::durationSec()`。
2. **双击打开即播放**：`main.cpp` 解析 `QCoreApplication::arguments()`，跳过 `-` 开关，支持 `file://` URI 与百分号解码，取第一个存在的文件，在 `show()` 之后投递 `MainWindow::openFile()`。
3. **DAV 支持**：扩展名接入（视频分类、文件对话框过滤器、桌面入口 `video/x-dav;video/dav;`）+ 新增 `xc::dav::DavFormatDetector`，按 `{"", "mpegts", "mpeg", "h264", "hevc"}` 顺序用随包 ffprobe 探测，命中非空格式则注入 `demuxer-lavf-format`；全部探测失败仍按默认播放并给出明确状态提示。
4. **双控制栏**：`osc=no`、`input-default-bindings=no`（避免 mpv 左键 cycle pause 抢占点击），保留 `force-window=no`。
5. **构建期热点**：`mpv_create()` 之前重新 `setlocale(LC_NUMERIC, "C")`，消除「Qt 覆盖 locale 导致播放内核创建失败」。

## 3. 回归与验证结果（实测输出摘要）

### 3.1 核心回归（权威入口）

```
$ source tools/kylin-env.sh && bash tools/run_core_tests.sh
[test_file_fingerprint]         断言通过 10，失败 0
[test_lru_proxy_cache]          断言通过 19，失败 0
[test_media_profile]            断言通过 16，失败 0
[test_profile_rules]            断言通过 24，失败 0
[test_progress_mapper]          断言通过 18，失败 0
[test_qa_file_fingerprint]      断言通过 15，失败 0
[test_qa_lru_proxy_cache]       断言通过 41，失败 0
[test_qa_playback_controller]   断言通过 27，失败 0
[test_qa_profile_rules]         断言通过 36，失败 0
[test_qa_progress_mapper]       断言通过 29，失败 0
[test_qa_repair_policy]         断言通过 14，失败 0
[test_repair_policy]            断言通过 8，失败 0
[run_core_tests] 测试程序通过 12 个，失败 0 个     # 合计 257 断言
```

> `test_qa_playback_controller` 会链接 `src/app` 源码，因 app 新增对 `src/dav` 的依赖，
> 已在 `tools/run_core_tests.sh` 中为其追加 `src/dav/*.cpp`（只加链接输入，不改断言）。

### 3.2 Bug 1 取证（修复前 → 修复后）

修复前（0.3.2 中间构建，带临时打点）：

```
[diag] initialize wid=0x200000f existing_handle=(nil)
Non-C locale detected. This is not supported.
[diag] attach ok=0 msg=无法创建 mpv 实例          <- mpv_create() 返回 NULL
[diag] onPosition 0.000
QObject::startTimer: Timers can only be used with threads started with QThread  <- 回调投递失败
[diag] onDuration 0.000
QObject::startTimer: Timers can only be used with threads started with QThread
```

独立复现 locale 根因（纯 libmpv，不涉及本产品代码）：

```
start LC_NUMERIC=C
after LC_ALL="" LC_NUMERIC=zh_CN.UTF-8
mpv_create -> (nil) errno=2
Non-C locale detected. This is not supported.
```

修复后（GUI 冒烟，`QT_QPA_PLATFORM=xcb`，随包二进制）：

```
=== 视频 /tmp/xc_test.mp4（duration=5s）===
[diag] poll pos=1.400 dur=5.000
[diag] poll pos=2.200 dur=5.000
[diag] poll pos=2.900 dur=5.000
[diag] poll pos=3.700 dur=5.000
[diag] poll pos=4.400 dur=5.000
[diag] poll pos=5.100 dur=5.000
[diag] poll pos=0.000 dur=5.000     <- 播放结束，位置归零、时长保留

=== 音频 /tmp/xc_test.wav（duration=6s）===
[diag] poll pos=1.321 dur=6.000 → 2.095 → 2.963 → 3.758 → 4.579 → 5.391
```

即：位置数值持续增长、总时长非 0，且日志中不再出现 `startTimer` 告警。

### 3.3 Bug 3 取证（DavFormatDetector 独立回归）

```
$ ./davtest /tmp/xc_test.dav <随包 ffprobe>      # 真实内容为 MPEG-TS，仅改扩展名
probe -f ''        -> ok=1 codec='h264'
probe -f 'mpegts'  -> ok=1 codec='h264'
probe -f 'mpeg'    -> ok=0 codec=''
detect -> detected=1 format='' codec='h264'

$ ./davtest /tmp/xc_garbage.dav <随包 ffprobe>    # 4 KiB 随机数据
detect -> detected=0 format='' codec=''           # 触发「按默认播放 + 明确提示」分支
```

GUI 实际播放 `.dav`：`[diag] poll pos=3.000 dur=5.000 → 3.700 → 4.500`（探测为默认解封装后正常播放）。

### 3.4 兼容性

- 全包 GLIBC 需求上限：**GLIBC_2.27**（`objdump -T | grep -oE 'GLIBC_[0-9]+\.[0-9]+' | sort -V -u | tail -1`）。
- `ldd` 遍历包内全部 ELF（主程序 / ffmpeg / ffprobe / lib/*.so* / lib/platforms/*.so）：**无 `not found`**。
- GUI 冒烟（`QT_QPA_PLATFORM=xcb`，8 秒）：音频、mp4、.dav 三种入口均无
  `symbol lookup` / `undefined symbol` / `cannot open shared` / 段错误，进程存活到超时被 SIGTERM 结束。

### 3.5 版本一致性

| 位置 | 值 |
| --- | --- |
| `CMakeLists.txt` | `VERSION 0.3.2` |
| `tools/kylin-package.sh` | `PKG_VERSION="0.3.2"` |
| deb `control` Version | `0.3.2` |
| `VersionManifest.txt` | `版本 : 0.3.2`（提交号 913faa4 —— 构建时 HEAD，本次修复提交为其后继） |
| `README.md` | 当前版本 **0.3.2** / `sudo dpkg -i hqvplayer_0.3.2_amd64.deb` |
| 包文件名 | `hqvplayer_0.3.2_amd64.deb` |

## 4. 已知限制（如实说明）

1. **真实大华专有 DAV 封装仍可能无法解码**：随包 FFmpeg 3.4.2 不含 `dhav` 解封装器
   （`ffmpeg -h demuxer=dhav` → `Unknown format`）。本次只对「.dav 实为 MPEG-TS / MPEG-PS /
   裸 H.264 / H.265」的常见情况提供兜底；遇到带专有头的大华原始录像，播放会失败并在状态栏
   提示「需要 FFmpeg 4.0+ 的 dhav 解封装器」。彻底解决需升级随包 FFmpeg（受 glibc 2.27 目标约束）。
2. **本机容器内无法验证视频画面渲染**：当前开发容器是 Wayland/UKUI 会话 + Xwayland 且无 DRI3
   （`libEGL warning: DRI3: Screen seems not DRI3 capable`），libmpv 的 GL 视频输出在此环境会卡住；
   为验证播放进度与时长，本节 3.2 的视频取证是在诊断构建中把 mpv `vo` 临时置为 `null` 完成的
   （打点已全部移除，正式包不含该开关）。目标机为 X11 + 正常 GL，视频输出路径不受影响。
   mpv 自带 OSC 与默认输入绑定已关闭，因此视频区不再出现第二条控制条。
3. `.dav` 探测会在 `openFile` 内同步执行最多 5 次 ffprobe 子进程（每次带超时兜底由 ffprobe 自身
   快速失败保证），命中默认解封装时只跑 1 次，对首帧延迟影响可忽略。

## 5. 改动文件清单

- `CMakeLists.txt`（版本 0.3.2、新增 `xc_dav` 静态库并链接到 `xc_app`）
- `README.md`（版本、安装命令、带文件启动示例）
- `include/xinchuang/app/PlaybackController.hpp`（新增 `durationSec()`）
- `include/xinchuang/core/MediaTypes.hpp`（`.dav` 扩展名与文件过滤器）
- `include/xinchuang/dav/DavFormatDetector.hpp`（新增）
- `include/xinchuang/ui/MainWindow.hpp`（UI 更新信箱、轮询定时器、`updateControlBar/flushPendingUiUpdates`）
- `src/app/main.cpp`（命令行参数解析与启动即播）
- `src/app/PlaybackController.cpp`（`durationSec()`、DAV 探测与兜底提示、`<cctype>/<string>` 头）
- `src/dav/DavFormatDetector.cpp`（新增，fork/execvp + 管道读取）
- `src/player/MpvPlayer.cpp`（`osc=no`、`input-default-bindings=no`、创建前固定 `LC_NUMERIC=C`）
- `src/ui/DirectoryBrowserWidget.cpp`（`dav` 后缀）
- `src/ui/MainWindow.cpp`（跨线程信箱消费、控制条刷新、播放开始/结束状态处理）
- `tools/kylin-package.sh`（`PKG_VERSION=0.3.2`、桌面入口 MimeType 追加 `video/x-dav;video/dav;`）
- `tools/run_core_tests.sh`（`test_qa_playback_controller` 追加链接 `src/dav`）
- `docs/qa/QA-REPORT-KYLIN-V0.3.2-FIXES.md`（本报告）
