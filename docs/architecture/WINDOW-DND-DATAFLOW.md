# 窗口级拖放数据流（0.5.2）

> 适用版本：HQvPlayer **0.5.2**（缺陷修复：把视频文件拖到软件窗口里不能播放）
> 关联报告：`docs/qa/QA-REPORT-KYLIN-V0.5.2-DND.md`

## 1. 缺陷根因

0.5.1 及更早，**只有** `xc::ui::PlaylistWidget` 接受拖放：

```text
$ grep -rn "setAcceptDrops\|dragEnterEvent\|dropEvent" src/      # 0.5.1 时
src/ui/PlaylistWidget.cpp:18:    setAcceptDrops(true);
src/ui/PlaylistWidget.cpp:70:    void PlaylistWidget::dragEnterEvent(...)
src/ui/PlaylistWidget.cpp:78:    void PlaylistWidget::dropEvent(...)
```

`MainWindow` 一处都没有。Qt 只把拖放事件交给"声明了自己接受拖放"的控件：

```cpp
// qtbase/src/widgets/kernel/qwidgetwindow.cpp (5.9/5.15 同构，内联在 handleDragEnterMoveEvent)
QWidget *widget = m_widget->childAt(event->pos());
if (!widget) widget = m_widget;
for (; widget && !widget->isWindow() && !widget->acceptDrops(); widget = widget->parentWidget()) ;
if (widget && !widget->acceptDrops()) widget = 0;
if (!widget) { event->ignore(); return; }
```

于是把视频拖到画面区 / 控制条 / 状态栏 / 右侧栏时：整条父链上没有任何 `acceptDrops()==true`
的控件 → 目标为空 → 事件被静默丢弃，界面毫无反应。

### 本机（麒麟 V11 + ukui 平台主题）的额外一层坑

`QT_QPA_PLATFORMTHEME=ukui` 会让**每个控件**各自拥有一个原生 X 窗口。实测枚举
（`tools/xdnd-drop-inject --scan`）拿到的是：

```text
[scan] 0x2200004 x=0 y=38 w=1180 h=680 ... title=HQvPlayer   ← 主窗口
[scan] 0x2200007 ... w=1180 h=653                             ← centralWidget
[scan] 0x220000b x=933 y=0 w=247 h=653                        ← 右侧 QTabWidget
[scan] 0x220000f x=0 y=0 w=933 h=591                          ← 视频区 VideoSurface
[scan] 0x2200015 x=0 y=591 w=933 h=62                         ← 控制条
[scan] 0x220001b x=0 y=653 w=1180 h=27                        ← 状态栏
```

而 XDND 的目标窗口是**拖放源自己按"光标下那个 X 窗口"选的**。也就是说：把文件拖到
画面中间时，`XdndEnter/Position/Drop` 全部发给视频区自己的 X 窗口（`0x…0f`），而不是
主窗口。若视频区不接受拖放，Qt 的父链上溯虽然理论上能走到主窗口，但实测
（先只给 `MainWindow` 开 `setAcceptDrops`、注入器瞄准顶层窗口）平台侧仍回
`XdndStatus accept=0` 且不产生任何控件级事件。

结论：**只给主窗口开拖放不够，视频区必须自己成为拖放落点**。这也是 0.5.2 最终实现
（"主窗口 + 视频区双落点 + 右侧栏拦截"）的直接原因。

## 2. 0.5.2 的实现结构

```text
                     ┌─────────────────────────────── MainWindow (QMainWindow, acceptDrops=true)
                     │  dragEnterEvent / dragMoveEvent / dragLeaveEvent / dropEvent
                     │        │
   XdndEnter/Position│        ▼
   XdndDrop          │  inspectDropMime(mime)               → DropPayload {media, nonLocal, unsupported, dirs}
   (X11 → Qt)        │        │
                     │        ├── updateDropHint(payload)   → VideoSurface::setDropHint("松开鼠标以播放：xxx")
                     │        │
                     │        └── dropEvent → handleDroppedPaths(localPaths, remoteCount)
                     │                 │
                     │                 ├── inspectPaths(): 目录展开本层媒体文件 / isMediaFile() 过滤 / 保序去重
                     │                 ├── 无可播放内容 → reportUnplayableDrop() 状态栏说明原因（不静默）
                     │                 ├── playlistWidget_->addFiles(全部)      ← 既有去重逻辑复用
                     │                 └── playMedia(第一个)
                     │                          └── controller_->openFile() / openAudioFile()
                     │                                └── .dav → DavFormatDetector → 代理 MKV → onVideoSource
                     │
   VideoSurface (acceptDrops=true) ── setDropForwarder(lambda) ──┐
        dragEnter/Move/Leave/Drop 原样转发 ───────────────────────┴─→ 同一套 MainWindow 处理函数
        paintEvent: 半透明遮罩 + 高亮边框 + 居中提示卡片（纯 QPainter，不碰 GL）

   rightTabs_（播放列表 / 文件浏览）内部控件：由 MainWindow::eventFilter 截获并转发
        （ukui 主题下事件落在列表 viewport 上会被忽略，实测平台侧 accept=0）
```

### 关键点

1. **两个落点、一套逻辑**：视频区 / 右侧栏只做"事件转发"，真正的判定与起播全在
   `MainWindow` 里，因此不会出现"拖到画面能播、拖到列表行为不同"的分叉。
2. **起播复用既有链路**：`playMedia()` → `controller_->openFile()`，`.dav` 仍在
   `openFile` 内部按 `isDahuaDav()` 分流到 DAV 转封装；音频走 `openAudioFile()`。
   拖放**不**直接把路径交给 mpv，避免"拖入能播但 DAV 转换 / 代理缓存 / 控制条不生效"。
3. **线程**：拖放回调只在 UI 线程到达，因此可以安全操作控件；反过来它们只调用
   `playMedia()` 这条 UI 线程入口，不跨线程碰播放内核（内核回调仍只写"UI 更新信箱"）。
4. **去重**：`PlaylistWidget::addFiles()` 按完整路径查重，同一次拖入内部先保序去重，
   因此重复拖同一个文件不会让列表膨胀。

## 3. 事件时序（以真实 X11 拖放为例，日志取自 `docs/qa/screenshots-v0.5.2-dnd/`）

```text
[inject] 主窗口 0x1000004（标题关键字：HQvPlayer），落点 root(690,378)，实际目标窗口 0x220000f
[inject] 已发送 XdndEnter（version=5, type=text/uri-list）
[inject] 已发送 XdndPosition（timestamp=2654230）
[inject] 已交出 text/uri-list（35 字节）
[inject] 收到 XdndStatus accept=1 action=304          ← Qt 侧确认接受
[inject] 已发送 XdndDrop，等待目标回取数据…
[inject] 已交出 text/uri-list（35 字节）
[inject] 收到 XdndFinished
--- 播放器侧 ---
[ui] 主窗口拖放接收：已启用
[ui] 拖放进入：可播放 1 个（非本地 0，不支持 0，目录 0）      ← MainWindow::dragEnterEvent
[ui] 软件解码启动（尺寸就绪）：/tmp/dnd-media/av-copy.mp4 640x360 @25fps，起始 0s
[ui] 软件解码启动（尺寸就绪）：…/proxy/73066d4a7ad42a9e.mp4 640x360 @25fps，起始 0.344577s
```

## 4. 已知限制

- **目录只展开本层**：拖入目录时只列该目录下（不含子目录）的媒体文件，并状态栏提示
  "（目录仅列出本层媒体文件）"。不做递归，避免误拖录像根目录时一次塞入上万条。
- **不下载网络链接**：`http/ftp/…` 一律忽略，状态栏给出"仅支持拖入本地媒体文件"。
- **XDND 注入自动化**：本机无 `xdotool`，真实拖放由 `tools/xdnd-drop-inject.c` 手工实现
  XDND v5 源端（见 QA 报告"自测方法"），其可信度说明也见该报告。
