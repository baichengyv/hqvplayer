# HQvPlayer

面向银河麒麟 V11（Kylin Linux Desktop V11, x86_64）的**本地视频 / 音乐播放器**。基于 C++17 + Qt 5 Widgets + libmpv，UI 采用简洁深色风格。

> ## 📥 下载 / 捐助支持
>
> **v0.7.0 安装包（麒麟 V11 x86_64）**：[hqvplayer_0.7.0_amd64.deb（约 46 MB）](https://github.com/baichengyv/hqvplayer/releases/download/v0.7.0/hqvplayer_0.7.0_amd64.deb)
>
> ```bash
> sudo dpkg -i hqvplayer_0.7.0_amd64.deb   # 装完注销重登一次，刷新桌面图标
> ```
>
> 免费使用，无强制依赖。如果觉得好用，欢迎在捐助时**留言或留下联系方式**提需求、报问题、说改进建议 —— 每一条我都会看。完整介绍、收款码与安装说明见 **[下载与支持页](docs/support/DOWNLOAD-AND-SUPPORT.md)**。


> 当前版本 **0.7.0**：**播放列表可删除** + **控制栏快进快退/上一条下一条对调** + **窄窗口不再挤压、中央按钮严格居中** + **桌面介绍改用 HQvPlayer 播放器**。0.7.0 的四项都来自用户实测反馈：
>
> 1. **播放列表添加了视频不能删除** —— 0.6.x 的 `PlaylistWidget::removeCurrent()` 只挂在键盘 Delete 键上，界面上没有任何鼠标可达的入口。0.7.0 补齐三处：**右键上下文菜单**（「从播放列表移除」支持多选 /「清空播放列表」/「播放所选」）、**条目 hover 时右侧出现的「×」按钮**（`PlaylistItemDelegate` 自绘 + `PlaylistWidget` 命中处理，两者共用 `removeButtonRect()` 同一份几何）、**侧栏头部新增「删除所选」图标按钮**；原有 Delete 键保留。删除通过新增的 `setItemsRemovedCallback` 通知 `MainWindow`：删掉的若是正在播放的条目，走既有 `stopPlayback()` 停播、清空画面与当前媒体、列表其余条目保留，高亮/选中状态同步刷新不悬空。
> 2. **快进快退与上一条下一条功能对调** —— 外侧一对（播放键左右，图标 `|◀` / `▶|`，`Glyph::PrevFrame`/`NextFrame`）改为**快退 10 秒 / 快进 10 秒**（新增 `Callbacks::onRewind`/`onForward`，走既有相对 seek + `surface_->seekTo`，并给 toast「快进 10 秒 → 00:40」；无媒体时提示「请先打开媒体文件」）；内侧一对（图标 `◀◀` / `▶▶`，`Glyph::PrevItem`/`NextItem`）是**上一个 / 下一个**。逐帧步进没有丢：移入「⋯」更多菜单的「上一帧 / 下一帧」，仍走 `stepFrame(±1)`。
> 3. **缩小后功能键挤在一块、打开媒体文件按钮偏了** —— `VideoSurface` 的 `setMinimumSize(640, 360)` 经 stage → leftColumn → splitter 上溯成整窗最小宽度（约 890px），窗口根本缩不到 640；0.7.0 降到 `320×180`，窗口可以真正缩到 640。同时控制栏新增**按自身可用宽度的分级降级**（`applyResponsiveLayout()`，由控制栏自身 `resizeEvent` 驱动）：音量滑条（保留静音键）→ 分辨率徽标 → 画中画 → 倍速 → 列表键 → **「⋯」更多键永远保留**，左侧 6 键与进度条任何宽度都保留；极端窄时再压缩按钮尺寸与间距（仍保证 ≥4px 间距、不重叠、不截断）。被隐藏的功能全部补进「⋯」菜单，功能一个不丢。中央「打开媒体文件」按钮从 `stage_` 的浮动兄弟控件改为 **`surface_` 的子控件**，坐标系与视频区 rect 完全一致，并在 surface `Resize` / splitter 拖动 / 侧栏显隐 / `LayoutRequest` / 进出全屏与迷你窗时立即定位 + 0ms/50ms 双次延迟校正，x/y clamp 到视频区内。
> 4. **桌面项介绍改用 HQvPlayer 播放器** —— 打包脚本模板、`MimeRegistrar` 兜底模板与本机已安装的用户级 `~/.local/share/applications/hqvplayer.desktop`、`~/桌面/hqvplayer.desktop` 统一为 `Comment=HQvPlayer 播放器 —— 本地视频 / 音乐播放（深色自绘界面）` / `Comment[en_US]=HQvPlayer — local video and music player (dark frameless UI)`，并去掉过期的「0.6.1 UI 改版」版本字样（版本会变，不写进介绍）。
>
> 0.6.2 的品牌图标（用户提供的 Q 标，抠图透明底）、0.6.1 的「停止」键上控制栏、0.6.0 的全自绘无边框圆角窗口 + `IconFactory` 全矢量图标体系全部保留。核心回归测试 **12 个程序 / 257 断言全绿**。
>
> 0.5.2 的修复（**把视频文件拖到软件窗口里不能播放**）仍在：0.5.1 及更早只有右侧 `PlaylistWidget` 接受拖放（`setAcceptDrops(true)` + `dragEnterEvent`/`dropEvent`），`MainWindow` 一处都没有；Qt 只把拖放事件发给"接受拖放"的控件，于是把视频拖到画面区 / 控制条 / 状态栏时事件被静默丢弃，界面毫无反应。0.5.2 让**整个主窗口成为拖放目标**（`MainWindow::setAcceptDrops(true)` + `dragEnterEvent`/`dragMoveEvent`/`dragLeaveEvent`/`dropEvent`），拖入时在视频区叠加半透明提示层（"松开鼠标以播放：xxx"），放下后按 `xc::core::isMediaFile()` 过滤本地文件、目录展开本层媒体文件、保持拖入顺序去重入列并**立即播放第一个**；起播与双击/命令行完全同一条链路（`playMedia → controller_->openFile`，`.dav` 仍走 DAV 转封装分支）。0.6.x 的 UI 改版没有改动这条链路，视频区 / 控制条 / 侧栏三个落点在 0.6.1 已重新实测；0.7.0 的播放列表改动同样没有触碰拖放路径（`PlaylistWidget` 仍继承 `QListWidget`、`objectName` 不变、`acceptDrops` 保持开启）。
>
> 0.5.1 的修复（**`.dav` 在银河麒麟上不被识别为视频**）仍在：系统里没有 `video/x-dav` 类型定义，`.dav` 会落到 `application/octet-stream`，文件管理器因此不认、右键「打开方式」也看不到 HQvPlayer；kare 兼容容器还把桌面入口导出到 `/opt/kare/usr/share/applications/`，不在宿主默认搜索路径里。0.5.1 在 `QApplication` 启动时做一次**用户级、无 root、幂等、静默**的注册：写入 `~/.local/share/mime/packages/hqvplayer.xml`（`*.dav` glob + `DAHUA`/`DHAV` magic）、改写并注册 `~/.local/share/applications/hqvplayer.desktop`（宿主可执行的 `kare run` 入口 + 绝对图标路径）、在 `~/.config/mimeapps.list` 补 `video/x-dav` 与 `video/dav` 关联且**不覆盖既有条目**。注册后 `xdg-mime query filetype *.dav` 返回 `video/x-dav`，双击/`gio open` 直接出画。
>
> 0.5.0 的修复（**任何视频播放即闪退**）仍在：麒麟 kare 容器内没有可用 GL/EGL，包内 libmpv 只编进了 `opengl` 一种 vo，mpv 初始化 EGL 会打断 X 连接；0.5.0 起改为**软件渲染视频输出**（mpv 只做音频 + 时钟 + seek，`vo=null`、`vid=no`，画面由随包 ffmpeg 解码成裸 `rgb32` 帧、Qt `QPainter` 光栅绘制，**彻底不碰 OpenGL**）。可回退开关 `HQV_VIDEO_BACKEND=mpv`。

## 功能范围（P0）

- 本地播放列表：多文件打开、拖拽入列、双击播放、扩展筛选
- mpv 播放内核：播放/暂停、seek、音量、倍速；**软件渲染后端**下只负责音频与时钟（`vo=null`）
- 软件视频输出：随包 ffmpeg 子进程解码裸 `rgb32` 帧 + Qt 光栅绘制（保持宽高比居中），以 mpv `time-pos` 为主时钟、落后 300ms 丢帧保同步；无 GL/EGL 环境可用
- 轻量探测：ffprobe/ffmpeg 子进程识别格式与编码信息
- 参数预设：按格式覆盖播放参数
- 全自动后台修复：畸形录像走代理链路自动修复
- LRU 缓存：代理结果本地缓存，遵循 XDG 缓存目录
- Qt Widgets 界面：左侧画面 + 悬浮控制条、右侧播放列表（可拖动分隔条）
- 音乐播放：常用音频格式（mp3/wav/flac/aac/m4a/ogg/opus/wma/ape…），走轻量路径无后台修复
- 本地歌词：自动加载与视频/音频同名的 `.lrc`，随进度高亮
- 抽帧导出：单帧截图（当前时间点）+ 区间批量抽帧，输出 PNG，默认在 `~/Pictures/HQvPlayer/frames`
- 默认程序：首次启动可一次设置视频与音频默认关联
- 大华监控录像：`.dav`（`DAHUA` 文件头 / `DHAV` 块）内置解封装，抽出裸流后重封装为 Matroska 播放，支持拖动与总时长；转换结果按指纹缓存在 `~/.cache/hqvplayer/dav`
- `.dav` 文件关联自愈：首次启动自动完成 `video/x-dav` 的 MIME 定义、桌面入口与默认关联（用户级、无 root、幂等），文件管理器双击即可播放；包内同时提供 `usr/share/mime/packages/hqvplayer.xml` 与 `postinst` 刷新，有 root 的原生安装装包即生效
- 交付：无需 root 的构建/回归脚本与可安装 `.deb`

明确排除：实时流、多画面、DRM。

## 环境要求

- 银河麒麟桌面 V11 x86_64（其他 glibc 发行版可类比，未实机验证）
- 系统已装 `ffmpeg` / `ffprobe`（提供探测与修复子进程）
- **无需 root**：所有依赖通过 `apt-get download` + `dpkg-deb -x` 解包到工作副本内的 `.local-deps/root/usr`，再用环境变量隔离使用

## 快速开始

```bash
cd xinchuang-local-player

# 1) 自举依赖（download + 解包，无 sudo；A/B/C 三阶段）
bash tools/kylin-bootstrap.sh

# 2) 载入环境变量（每次新终端先 source）
source tools/kylin-env.sh

# 3) 核心回归测试（12 程序 / 257 断言）
bash tools/run_core_tests.sh

# 4) 构建 GUI 可执行文件
bash tools/kylin-build.sh

# 5) 启动播放器（xcb 平台，兼容 mpv wid 嵌入）
bash tools/kylin-run.sh

# 6) 打包自包含 .deb（产物在 build/package/）
bash tools/kylin-package.sh

# 7) 完整验证（含降级路径、版本清单、黑名单校验）
bash tools/kylin-verify.sh
```

## 安装

```bash
sudo dpkg -i hqvplayer_0.7.0_amd64.deb
hqvplayer                      # 命令行启动，或在应用菜单点 HQvPlayer
hqvplayer /path/to/video.dav   # 也可直接带文件启动（桌面双击即是此路径）
```

`.deb` 自带 Qt / libmpv / FFmpeg 共享库与 xcb 平台插件，安装目录 `/opt/hqvplayer`，启动脚本位于 `/usr/bin/hqvplayer`，已预设库路径与 `LC_NUMERIC=C`。

## 使用提示

- 点画面中央「打开媒体文件」按钮选择本地视频或音频；也可以**直接把文件/目录拖进窗口任意位置**（画面区、控制条、右侧栏/播放列表均可），松开即开始播放第一个文件，其余按拖入顺序进播放列表
- **删除播放列表条目**（0.7.0）：三种鼠标入口任选 —— ① 在条目上**点右键** →「从播放列表移除」（支持 Ctrl/Shift 多选）或「清空播放列表」；② 鼠标**悬停条目**，点右侧出现的「×」；③ 点侧栏头部标题栏右边的「×」图标（「删除所选」）。键盘 Delete 键照旧可用。删掉正在播放的条目会自动停播并清空画面，列表其余条目保留
- 控制条左组 `[快退 10 秒][播放/暂停][停止][快进 10 秒]` + `[上一个][下一个]`（0.7.0 对调）：**外侧一对 `|◀` / `▶|` 是快退/快进 10 秒**，**内侧一对 `◀◀` / `▶▶` 是上一个/下一个**；**停止键**清空画面并把进度归零（播放列表保留），无媒体时置灰不可点
- 控制条右侧「⋯」菜单：**上一帧 / 下一帧**（逐帧步进，0.7.0 起入口在这里）、截图保存（当前画面 → PNG）、批量抽帧（按区间与帧率导出 PNG 帧）；窗口变窄时倍速 / 音量 / 分辨率信息 / 画中画 / 列表显隐也会自动补进这个菜单，功能一个不丢
- 音乐播放时，把同名 `.lrc` 放在音频同目录（如 `song.mp3` 配 `song.lrc`）即自动加载歌词
- 抽帧输出：默认 `~/Pictures/HQvPlayer/frames`，可用环境变量 `XC_FRAME_DIR` 覆盖
- 首次启动询问是否设为默认视频和音乐播放器，之后可在系统设置中更改
- 缓存目录：`~/.cache/hqvplayer/proxy`
- 视频后端：默认 `software`（mpv 出时钟、Qt 画画面）；设有可用 GL 的机器可用 `HQV_VIDEO_BACKEND=mpv` 回到 mpv 自身出画（麒麟兼容容器内会闪退，仅供排查对比）

## 文档索引

| 文档 | 说明 |
|---|---|
| `docs/product/PRD-MVP.md` | 原始 P0 产品需求 |
| `docs/product/PRD-KYLIN-INCREMENT.md` | 银河麒麟移植增量 PRD |
| `docs/architecture/IMPLEMENTATION-DESIGN.md` | 原始实现设计 |
| `docs/architecture/IMPLEMENTATION-DESIGN-KYLIN.md` | 麒麟移植增量设计与任务分解 |
| `docs/architecture/ADR-001` ~ `ADR-005` | 架构决策记录（播放内核、兼容策略、依赖打包、范围边界、本地依赖前缀） |
| `docs/qa/QA-REPORT.md` | macOS 基线 QA 报告 |
| `docs/qa/QA-REPORT-KYLIN.md` | 麒麟环境独立回归 QA 报告 |
| `docs/kylin/KYLIN-ADAPTATION-NOTES.md` | 麒麟适配已验证 / 未验证逐条清单 |
| `docs/architecture/软件渲染视频输出.md` | 0.5.0 软件渲染视频后端设计与数据流 |
| `docs/qa/QA-REPORT-KYLIN-V0.5.0-SOFTWARE-RENDER.md` | 0.5.0 闪退修复的容器内实测记录 |
| `docs/architecture/DAV-MIME-REGISTRATION.md` | 0.5.1 `.dav` MIME 用户级自动注册的设计与幂等策略 |
| `docs/qa/QA-REPORT-KYLIN-V0.5.1-MIME.md` | 0.5.1 `.dav` 识别修复的自测与验收记录 |
| `docs/qa/QA-REPORT-KYLIN-V0.5.2-DND.md` | 0.5.2 窗口级拖放修复的自测与验收记录 |
| `docs/architecture/WINDOW-DND-DATAFLOW.md` | 0.5.2 拖放数据流（事件 → 过滤 → 入列 → 起播） |
| `docs/support/DOWNLOAD-AND-SUPPORT.md` | 下载页：分享文案、安装步骤、捐助收款码与留言说明 |

## 已知限制

- `.dav` 的 MIME 注册发生在应用首次启动时（用户级方案无需 root，但要求先启动过一次）；若注册前已双击过 `.dav`，文件管理器缓存了旧映射，需重启文件管理器（或注销重登）才会看到新关联。
- 软件渲染为 CPU 解码 + CPU 缩放：4K 高码率片源在低端机型上可能丢帧（会按 300ms 阈值丢帧保同步）。
- seek 依赖 ffmpeg `-ss` 关键帧定位：监控类长 GOP 片源首次出帧约 200~400ms（seek 期间保留上一帧，不黑屏）。
- 无音轨视频为拿到可靠时钟，mpv 侧保留视频解复用（`aid=no`、`vo=null`），该场景视频被解码两次（多占约一路软解 CPU）。
- 授权边界（FFmpeg / libmpv 的 LGPL/GPL 与 Qt 授权模式）在正式分发前需书面核对。
- ARM64 / LoongArch 仅提供交叉工具链配置，未做实机验证。

## 许可

业务源码延续原项目授权约定；第三方依赖（Qt5 / libmpv / FFmpeg）各自遵循其上游许可，正式分发前请完成授权边界核对。
