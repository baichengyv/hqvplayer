# QA 报告：0.5.2 窗口级拖放修复（银河麒麟 V11）

- 缺陷：**把视频文件拖到软件窗口里不能播放**（0.5.1 及更早）
- 被测产物：`build/package/hqvplayer_0.5.2_amd64.deb`
  （45,262,104 字节；sha256 `15ded5558fd9cdda53aeb55c57237f3a09d7862583104ea40b4b80f94cca6d7f`；
  compat227 构建：Qt 5.9.5 / libmpv 1.25.0 / FFmpeg 3.4.2）
- 运行方式：`dpkg-deb -x` 解包 + `kare run --run_direct` / 直接执行包内二进制（无 sudo，不装包）
- 环境：银河麒麟桌面操作系统 V11（x86_64，1280×800，`QT_QPA_PLATFORMTHEME=ukui`）
- 日期：2026-12-10

## 1. 结论

| 项 | 结论 |
|---|---|
| 拖到**画面区 / 控制条 / 状态栏 / 右侧播放列表** 都能播放 | **通过**（真实 X11 拖放注入 + 截图，5 个落点全部 `accept=1`） |
| 拖动经过有明确视觉提示 | **通过**（视频区叠加遮罩+边框+"松开鼠标以播放：文件名"） |
| 只接受本地文件，网络链接明确提示 | **通过**（`accept=0`，状态栏"仅支持拖入本地媒体文件…"） |
| `.dav` 仍走 DAV 转封装分支 | **通过**（代理 `…/proxy/dav/22b2733875400f84.mkv` 被解码，画面出画） |
| 目录拖入 | **通过（限本层）**：只列本层媒体文件并在状态栏说明 |
| 多文件保序 / 去重 | **通过**（音频+视频 2 条按序入列；重复文件与非媒体文件被忽略，列表仍 1 条） |
| 核心回归 | **通过**：12 程序 / 257 断言全绿，退出码 0 |
| 麒麟 verify | **通过**：`build/kylin/verify-summary.txt` 硬失败 0，结论 PASS（14 通过 / 6 跳过） |
| 既有功能回归 | **通过**：命令行传参打开 mp4 / DAV / 音频正常；日志 `XIO`=0、`X11 connection broke`=0 |
| 版本一致性 | **通过**：五处全部 0.5.2（见 §6） |

## 2. 改动清单

| 文件 | 改动 |
|---|---|
| `include/xinchuang/ui/MainWindow.hpp` | 新增拖放 4 个 `protected` 覆写、`DropPayload` 结构、`inspectPaths/inspectDropMime/handleDroppedPaths/updateDropHint/clearDropHint/reportUnplayableDrop` 私有方法 |
| `src/ui/MainWindow.cpp` | 构造里 `setAcceptDrops(true)`；实现 `dragEnterEvent/dragMoveEvent/dragLeaveEvent/dropEvent`；统一落点 `handleDroppedPaths()`（`isMediaFile()` 过滤 → 目录展开本层 → 保序去重 → `addFiles` → `playMedia(第一个)`）；视频区/右侧栏拖放转发接线；`eventFilter` 截获右侧栏内部控件的拖放事件；播放列表拖放回调改为走统一落点；`[ui] 拖放进入：…` 日志 |
| `include/xinchuang/ui/VideoSurface.hpp` / `src/ui/VideoSurface.cpp` | `setAcceptDrops(true)` + `setDropForwarder()` + 四个拖放回调转发；`setDropHint/clearDropHint/paintDropHint`（纯 `QPainter`：半透明遮罩 + 3px 高亮边框 + 居中圆角提示卡片）；`activeMediaPath()` 供自测取证 |
| `include/xinchuang/ui/PlaylistWidget.hpp` / `src/ui/PlaylistWidget.cpp` | `filesDroppedCallback` 改为返回 `bool`；`dropEvent` 不再自己入列，整份原始路径交给 `MainWindow::handleDroppedPaths`（无回调时保留原行为，供独立使用） |
| `tests/qt/dnd_probe.cpp`（新增） | 拖放自测探针：真实 `MainWindow` + 真实 `PlaybackController` + 真实 mpv/ffmpeg，注入 `QDragEnterEvent/QDragMoveEvent/QDropEvent`，断言播放列表条目数 / 是否出画 / 提示层，并抓窗口截图 |
| `tools/xdnd-drop-inject.c`（新增，仅自测） | 纯 Xlib 实现的 XDND v5 **拖放源**（Enter/Position/Drop/SelectionRequest 应答/XdndFinished），支持 `--at x,y`、`--hover-shot`、`--drop-shot`、`--scan` |
| `CMakeLists.txt` | `project(... VERSION 0.5.2)`；新增 `hqvplayer-dnd-probe` 目标（只在 Qt5+mpv 齐备时存在，**不 install、不打包**） |
| `tools/kylin-package.sh` | `PKG_VERSION="0.5.2"` |
| `tools/kylin-verify.sh` | 结论文档里的改动边界说明改为 0.5.2 口径（自动生成 `docs/kylin/KYLIN-ADAPTATION-NOTES.md`） |
| `build/kylin/baseline.sha256`、`.local-deps/baseline.sha256` | 因**允许改动**的 `src/ui/**`、`include/xinchuang/ui/**` 6 个文件变化，同步这 6 行 hash（`MainWindow.hpp`、`MainWindow.cpp`、`VideoSurface.hpp`、`VideoSurface.cpp`、`PlaylistWidget.hpp`、`PlaylistWidget.cpp`）；**条数仍是 80，未增删条目**；`src/core/**`、`src/probe/**`、`src/repair/**` 未触碰 |
| `README.md` | 版本行改 0.5.2 + 拖放修复说明 + 使用提示 + 文档索引 |
| `docs/architecture/WINDOW-DND-DATAFLOW.md`（新增） | 拖放数据流、ukui 原生窗口坑、时序日志、已知限制 |
| `docs/qa/QA-REPORT-KYLIN-V0.5.2-DND.md`（本文件）、`docs/qa/screenshots-v0.5.2-dnd/`（证据） | 自测与验收记录 |

**未触碰**：`src/core/**`、`src/probe/**`、`src/repair/**`、`src/player/**`、`src/dav/**`、`src/video/**`、
`src/app/**`（除版本号经 CMake 注入外无改动，`MimeRegistrar` 的标记文件名由 `XC_APP_VERSION` 宏派生，
随 `PROJECT_VERSION` 自动变成 `.hqvplayer-0.5.2`，无需改代码）、RUNPATH 三处、`XC_ENABLE_GPL=OFF`、
未引入任何新依赖/Qt6/QML/`QOpenGLWidget`。

## 3. 构建

```bash
source tools/kylin-env.sh
bash tools/kylin-build.sh        # → [kylin:env] 全量构建（含 GUI 目标）成功；error/warning 计数 0
bash tools/compat227-build.sh    # → [compat227] 完成；产出 build/package/hqvplayer_0.5.2_amd64.deb
```

- `build/kylin/build-full.log`：`grep -cE "error:|warning:"` → **0**
- compat227 构建日志：`grep -cE "error:|warning:"` → **0**（唯一的 "error" 字样是 dpkg-deb 临时目录回收的
  `[safe-delete][diag]` 噪声，与编译无关）

## 4. 拖放实测（关键）

### 4.1 方法一：真实 X11 拖放（XDND v5 注入）

本机没有 `xdotool`/`xte`，因此写了 `tools/xdnd-drop-inject.c`（纯 Xlib 拖放**源**）：

- 设 `XdndAware`、用 `XSetSelectionOwner` 持有 `XdndSelection`；
- 先用 `XWarpPointer` 把光标移到落点，再用 `XQueryPointer` 取"光标下 root 的直接子窗口"，
  由此**逐层向下找最深的 `XdndAware` 窗口**（真实拖放源就是这么选目标的）；
- 依次发 `XdndEnter(v5, text/uri-list)` → `XdndPosition` → 截图 → `XdndDrop`，
  期间响应目标的 `SelectionRequest`（交出 `text/uri-list`），最后等 `XdndFinished`。

编译与运行：

```bash
gcc -O2 -o /tmp/xdnd-drop-inject tools/xdnd-drop-inject.c \
    -I.local-deps/root/usr/include \
    -L.local-deps/root/usr/lib/x86_64-linux-gnu -lX11

# 包内二进制 + 包内库直接跑（等价于 kare 容器内环境）
env LD_LIBRARY_PATH=/tmp/dnd052i/opt/hqvplayer/lib \
    QT_QPA_PLATFORM=xcb QT_QPA_PLATFORM_PLUGIN_PATH=/tmp/dnd052i/opt/hqvplayer/lib/platforms \
    QT_PLUGIN_PATH=/tmp/dnd052i/opt/hqvplayer/lib LC_NUMERIC=C XC_SKIP_DEFAULT_PROMPT=1 \
    XC_FFMPEG=/tmp/dnd052i/opt/hqvplayer/bin/ffmpeg XC_FFPROBE=/tmp/dnd052i/opt/hqvplayer/bin/ffprobe \
    /tmp/dnd052i/opt/hqvplayer/bin/hqvplayer &

DISPLAY=:0 /tmp/xdnd-drop-inject --file /tmp/dnd-media/av-copy.mp4 \
    --hover-shot /tmp/x11-hover.png --drop-shot /tmp/x11-drop.png --settle 9
```

#### 结果 A：拖到视频区（mp4）

`docs/qa/screenshots-v0.5.2-dnd/x11-inject-mp4.log`：

```text
[inject] 主窗口 0x1000004（标题关键字：HQvPlayer），落点 root(690,378)，实际目标窗口 0x220000f
[inject] 已发送 XdndEnter（version=5, type=text/uri-list）
[inject] 已发送 XdndPosition（timestamp=2654230）
[inject] 已交出 text/uri-list（35 字节）
[inject] 收到 XdndStatus accept=1 action=304
[inject] 已发送 XdndDrop，等待目标回取数据…
[inject] 已交出 text/uri-list（35 字节）
[inject] 收到 XdndFinished
[inject] 数据交出=1
```

播放器侧 `docs/qa/screenshots-v0.5.2-dnd/x11-app-mp4.log`：

```text
[ui] 主窗口拖放接收：已启用
[ui] 拖放进入：可播放 1 个（非本地 0，不支持 0，目录 0）
[ui] 软件解码启动（尺寸就绪）：/tmp/dnd-media/av-copy.mp4 640x360 @25fps，起始 0s
[ui] 软件解码启动（尺寸就绪）：…/proxy/73066d4a7ad42a9e.mp4 640x360 @25fps，起始 0.344577s
```

截图：

- `docs/qa/screenshots-v0.5.2-dnd/x11-hover-video.png` —— 拖动经过：视频区蓝色高亮边框 +
  居中卡片"**松开鼠标以播放：av-copy.mp4**"
- `docs/qa/screenshots-v0.5.2-dnd/x11-drop-video.png` —— 放下后：彩条画面出画、
  控制条 `00:08 / 00:10`、右侧播放列表出现 `/tmp/dnd-media/av-copy.mp4`、状态栏"已切换到优化代理"

#### 结果 B：拖到视频区（大华 .dav）

`x11-inject-dav.log`：`accept=1`，`[ui] 拖放进入：可播放 1 个`，
`[ui] 软件解码启动：…/proxy/dav/22b2733875400f84.mkv 1280x960` ——
**证明拖入路径仍走 `openFile()` 的 DAV 转封装分支**（不是直接喂原文件给 mpv）。

- `docs/qa/screenshots-v0.5.2-dnd/x11-hover-dav.png`（提示"松开鼠标以播放：NVR_ch1_main_…dav"）
- `docs/qa/screenshots-v0.5.2-dnd/x11-drop-dav.png`（电梯监控画面出画，`00:09 / 01:02`，
  状态栏"大华 DAV 已转换，命中缓存直接播放"）

#### 结果 C：整窗任意落点（5 个点）

`docs/qa/screenshots-v0.5.2-dnd/points-app.log`（脚本见 §7）：

| 落点 | root 坐标 | 实际目标 X 窗口 | accept |
|---|---|---|---|
| 画面中央 | 690,378 | 0x220000f（视频区） | **1** |
| 控制条 | 400,600 | 0x220000f（视频区） | **1** |
| 状态栏 | 600,676 | 0x2200015（状态栏） | **1** |
| 播放列表 | 1000,120 | 0x220000b（右侧栏） | **1** |
| 视频区左上 | 60,60 | 0x220000f（视频区） | **1** |

5 次拖放均触发 `[ui] 拖放进入` 并起播（`软件解码启动` 共 6 行，含代理切换）。
拖到播放列表后的出画截图：`docs/qa/screenshots-v0.5.2-dnd/x11-drop-playlist.png`（`00:08 / 00:10`）。

> 修复过程中实测到：**只给 `MainWindow` 开 `setAcceptDrops` 是不够的**。ukui 平台主题下
> 每个控件都有独立原生 X 窗口，把事件注入顶层窗口时 Qt 回 `accept=0` 且不产生控件级事件；
> 必须先给视频区（以及右侧栏）各自开拖放落点，见 `docs/architecture/WINDOW-DND-DATAFLOW.md`。

### 4.2 方法二：进程内 Qt 拖放事件探针（`hqvplayer-dnd-probe`）

```bash
# 探针与包内二进制同源构建，放进解包目录后与包内库一起运行
cp build/kylin-compat227/bin/hqvplayer-dnd-probe /tmp/dnd052i/opt/hqvplayer/bin/
env LD_LIBRARY_PATH=/tmp/dnd052i/opt/hqvplayer/lib … \
    /tmp/dnd052i/opt/hqvplayer/bin/hqvplayer-dnd-probe --file … --wait 6 --shot … --expect-items 1 --expect-frame 1
```

7 个场景全部 `exit=0`（日志在 `docs/qa/screenshots-v0.5.2-dnd/final-*.log`）：

| 场景 | 命令要点 | 结果 |
|---|---|---|
| 单个 mp4 | `--file av.mp4 --expect-items 1 --expect-frame 1` | `playlistCount=1`、`hasFrame=1` |
| 大华 .dav | `--file NVR…dav --wait 12` | `playlistCount=1`、`hasFrame=1`、`activeMediaPath=…/proxy/dav/22b2733875400f84.mkv` |
| 拖动经过 | `--hover --expect-hint 1 --expect-items 0` | `DragMove accepted=1 dropHint=1`，`dragLeave` 后 `dropHint=0` |
| 网络链接 | `--url http://example.com/x.mp4 --expect-rejected` | `Drop accepted=0`、`playlistCount=0`，状态栏"仅支持拖入本地媒体文件，未打开任何内容；另有 1 个非本地链接已忽略" |
| 目录 | `--file dir1`（内含 clip.mp4 + readme.txt） | `playlistCount=1`、`hasFrame=1`，状态栏"（目录仅列出本层媒体文件）" |
| 混合保序 | `--file tone.mp3 --file av.mp4` | `playlistCount=2`，先播 `tone.mp3`（音频，`hasFrame=0` 属预期） |
| 去重 + 过滤 | 同一 mp4 ×2 + notes.txt | `playlistCount=1`，状态栏"已忽略 1 个不支持的文件" |

截图：`docs/qa/screenshots-v0.5.2-dnd/probe-hover.png`（提示层）。

## 5. 核心回归与 verify

```text
$ source tools/kylin-env.sh && bash tools/run_core_tests.sh
[run_core_tests] 测试程序通过 12 个，失败 0 个     （退出码 0）

断言：10+19+16+24+18+15+41+27+36+29+14+8 = 257
```

> 本轮**未新增** core 测试程序（新增的拖放探针是 Qt GUI 程序，放在 `tests/qt/`，
> 不参与 `run_core_tests.sh` 的纯 g++ 编译集合），因此程序数仍是 12、断言数仍是 257。

```text
$ bash tools/kylin-verify.sh
[verify] 全部硬性验收项通过，报告：build/kylin/verify-summary.txt
已验证项：14；未验证项：6；硬失败项：0
结论：PASS（符合主验收或 PRD §5.2 降级验收）
```

黑名单比对：`sha256sum -c build/kylin/baseline.sha256` → **80/80 OK**（两个基线文件内容一致）。

## 6. 版本一致性（五处）

```text
① CMakeLists.txt:2:project(xinchuang_local_player VERSION 0.5.2 LANGUAGES CXX)
② tools/kylin-package.sh:17:PKG_VERSION="0.5.2"
③ README.md:5:> 当前版本 **0.5.2**：修复 **把视频文件拖到软件窗口里不能播放**的缺陷 …
④ build/kylin/VersionManifest.txt:4:版本          : 0.5.2
   build/kylin-compat227/VersionManifest.txt:4:版本          : 0.5.2
   包内 opt/hqvplayer/share/VersionManifest.txt:4:版本          : 0.5.2
⑤ src/app/MimeRegistrar.cpp:614: packageDir + QStringLiteral("/.hqvplayer-") + version   ← 由 XC_APP_VERSION 宏派生，编译期注入 PROJECT_VERSION
   ~/.local/share/mime/packages/.hqvplayer-0.5.2 （运行期实测生成，2026-12-10 19:49）
$ dpkg-deb -f build/package/hqvplayer_0.5.2_amd64.deb Version
0.5.2
```

## 7. 既有功能回归

```bash
# 命令行传参打开（等价于桌面双击），每项运行 9s 后截图并 kill
env … "$PKG/bin/hqvplayer" <媒体文件>
```

| 用例 | 结果 | 证据 |
|---|---|---|
| mp4 | 出画，`软件解码启动` 2 行 | — |
| 大华 DAV | 出画，`00:07 / 01:02`，状态栏"大华 DAV 已转换，命中缓存直接播放" | `regress-cli-dav.png` |
| 音频 mp3（4s 正弦） | 时长识别 `00:04`，播放到结尾（状态栏"播放结束"） | `regress-cli-mp3.png` |

窗口日志统计（三次运行）：`XIO`=**0**、`X11 connection broke`=**0**。

## 8. 已知限制 / 未验证项

1. **目录仅展开本层**（不递归），状态栏会明确写出这一点。
2. **XDND 注入可信度**：`tools/xdnd-drop-inject.c` 是手工实现的 XDND v5 源端，
   目标是 Qt 自带实现。它验证了"X11 事件 → Qt xcb 插件 → 控件 → 起播"整条链路，
   与真实文件管理器（peony/Nautilus）的差异只在源端实现细节（是否走 `XdndProxy`、
   是否发送 `XdndTypeList` 等）。测试中 Qt 侧正常回 `XdndStatus accept=1` 并主动回取
   `text/uri-list`，行为与真实源一致。
3. **未做真实 `dpkg -i` / `kare -i` 安装**：无 sudo，按约定用 `dpkg-deb -x` 解包运行；
   `postinst` 的实际执行仍未实机验证（与 0.5.1 一致，属未验证项）。
4. **真实鼠标拖放**未做（本机无 xdotool/xte，且无人在环），以 §4.1/§4.2 两类注入替代。
5. 进程内探针 `hqvplayer-dnd-probe` 只在 GUI 依赖齐备时构建，**不安装、不打包**，
   `.deb` 内容与 0.5.1 结构一致（只多了版本号变化）。
