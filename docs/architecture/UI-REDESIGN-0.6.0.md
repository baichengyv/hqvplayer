# HQvPlayer 0.6.0 UI 全面改版 · 系统设计与任务分解

- 版本：0.6.0（基线 0.5.2）
- 作者：架构师 高见远
- 输入：`clipboard-2026-12-11T13-35-36-582Z-22afb50b.jpg`（UI 稿 1920×1080）、`clipboard-2026-12-11T13-35-36-580Z-ee665797.jpg`（Logo 1824×1824）、PRD/需求摘录
- 产出：本文件 + `ui-0.6.0-class-diagram.mermaid` + `ui-0.6.0-seq-{1-startup,2-drag,3-resize,4-playback}.mermaid`（一个 .mermaid 文件只能放一张图，故拆 4 个）
- 范围：`src/ui/**`、`src/app/**`、`resources/**`（新增）、`tools/**`；**不动** `src/core/**`、`src/probe/**`、`src/repair/**`

---

## 0. 结论先行（10 条硬决策）

| # | 决策 | 理由（一句话） |
|---|---|---|
| D1 | 图标**不用 SVG 文件渲染**，改为 `IconFactory` 用 `QPainterPath` 在代码里画 | 交付 Qt 5.9.5 **没有 libQt5Svg**（见 §3.1 实测），`QSvgRenderer` 根本链不上；QPainter 方案零依赖、可随主题变色、DPI 无关 |
| D2 | 单色线性图标**靠多 mode 的 QPixmap 着色**（`QIcon::Normal/Active/On` 各画一张不同颜色的 pixmap） | Qt 5.9 的 `QIcon` 不支持 CSS 着色，但 `QIcon` 天然支持多 mode，`QAbstractButton` 悬停自动用 `Active` mode，换色零成本 |
| D3 | 窗口圆角**主用 `setMask(QRegion)`**（X Shape 扩展），透明度模式只是可选增强 | kare 容器/ukui 不保证有合成器；mask 无合成器也生效，且**能裁掉子控件的方角**（这是真正会翻车的点） |
| D4 | 无边框拖动**自己算差值 `move()`**，不用 `startSystemMove()` | 实测 Qt 5.9.5 头文件里**没有** `QWindow::startSystemMove/startSystemResize`（§3.2），该方法 5.10 才有 |
| D5 | 拖动/缩放/光标统一在 `FramelessWindow` 的 `qApp` 级 `eventFilter` 里处理，`TitleBar` 只发信号 | ukui 下每个控件可能是独立原生 X 窗口，按在标题栏/控制条上时事件落在子窗口，只有 `qApp` 过滤器能 100% 先看到 |
| D6 | Logo 用**同一份 C++ 程序化绘制**（`brand::paintLogo`）产出：窗口图标 / 关于框 / 桌面图标 PNG 序列 | 本机**没有任何 SVG 光栅化器**（rsvg-convert/inkscape/cairosvg 全缺，§3.5），唯一可用光栅化器就是 Qt 自己 |
| D7 | QSS 用「令牌头文件 + 单文件 theme.qss + 启动时 `@token` 文本替换」 | Qt 5.9 无 CSS 变量，替换法等效且能集中管理；QSS 能力子集只用到 `border-radius`/`qlineargradient`/`rgba()` |
| D8 | 状态提示从 `QStatusBar` 改为**视频区左下角浮层 toast**（画在 `VideoSurface::paintEvent` 里） | 设计稿没有状态栏；画在已有 painter 里可避开「独立原生子窗口」的透明/遮挡坑 |
| D9 | 「画中画」实现为**迷你置顶窗**（同一窗口缩小 + `WindowStaysOnTopHint`），不做第二窗口镜像 | 第二窗口要搬 `VideoSurface`，会重建原生句柄并需要给 mpv 重绑 wid，风险远大于收益 |
| D10 | 「上一帧/下一帧」实现为**暂停 + 按帧时长精确 seek**（±1/fps，fps 未知用 ±0.04s） | 当前架构 mpv 只出音频+时钟、画面由 ffmpeg 子进程解码，无法真正的逐帧解码 |

---

## 1. 现状复核（改前的真实结构）

```
MainWindow(QMainWindow, 系统标题栏)
└─ centralWidget
   └─ QVBoxLayout
      └─ QSplitter(H)
         ├─ leftPane(QVBoxLayout)
         │  ├─ VideoSurface            ← QPainter 软件渲染，自带 dropHint 叠层
         │  ├─ centerOpenButton(QPushButton, 手工定位盖在 surface 上)
         │  ├─ lyricsWidget(LyricsWidget, 手工定位)
         │  └─ PlayerControlBar        ← 12 个 Unicode 字符按钮的 QHBoxLayout
         └─ rightTabs(QTabWidget)
            ├─ PlaylistWidget(QListWidget)
            └─ DirectoryBrowserWidget
   + setStatusBar(StatusBar)            ← QStatusBar
```

关键事实（已逐条读源码确认）：

1. `PlayerControlBar` 全部图标是 Unicode 字符（`◀◀ ▶ ■ ⛶ ☰ ▣ ▤`），无任何图标资源；`resources/` 目录不存在，无 `.qrc`。
2. 样式全部写死在各控件的 `const char* kXxxStyle` 里（`MainWindow.cpp:61`、`PlayerControlBar.cpp:40`），重复且无法统一改主题。
3. `MainWindow` 已经 `qApp->installEventFilter(this)`（`MainWindow.cpp:256`），这是 D5 的现成挂载点。
4. `VideoSurface` 已经是纯 QPainter 光栅渲染 + `setDropHint()` 叠层机制，可以零成本扩展出 toast 与中央按钮绘制。
5. `tests/qt/dnd_probe.cpp` 用 `findChild("videoSurface")` / `findChild("playlistWidget")` 定位控件 → **这两个 objectName 必须保留**。
6. `tools/kylin-package.sh`：`PKG_VERSION="0.5.2"`、`Icon=hqvplayer`、只装 `hicolor/scalable/apps/hqvplayer.svg`（内容是一个蓝三角占位图，要换掉）。
7. `MimeRegistrar.cpp:82-85` 把用户级 `.desktop` 的 `Icon=` 改写成**绝对路径 .svg**，新增 PNG 后要改成优先 PNG。

---

## 2. 设计稿量化（ImageMagick 实测）

采样方法：`convert <img> -crop 1x1+X+Y +repage -depth 8 txt:-`，JPEG 有 ±2 噪声，下表取众数。

### 2.1 窗口几何（稿内：窗口位于 (91,73)，尺寸 1697×924）

| 元素 | 稿内实测 | @1180×680 目标 | 说明 |
|---|---|---|---|
| 窗口圆角 | 24 px（曲线拟合，圆心半径法） | **16** | `x=91,y=100` 与 `y=74,x=114` 拟合出 r≈24 |
| 边框 | 1 px `#2B2C2F` | 1 px | 沿窗口外缘一圈亮线 |
| 标题栏高 | 66 px（y 76→141） | **44** | 66×0.695=45.9 |
| 标题文字左内边距 | 34 px（窗口左 91→文字 125） | **24** | |
| 标题字号 | cap 高 15 px ⇒ ≈21 px 字号 | **15 px** | 文字 "HQvPlayer" 宽 121⇒84 px |
| 窗口按钮 | 3 个，图标中心 ≈1656/1712/1766，间距 56 | **44×44 命中区，图标 16，右侧留 8** | 关闭按钮贴近右缘 |
| 侧栏总宽 | 430 px（=25.3%） | **300**（可拖拽） | 1356→1786 |
| 侧栏卡片外边距 | 上/右 约 12 px | **8** | |
| 侧栏卡片圆角 | ≈14 | **10** | |
| 视频区 | 1261×696 `#0E0E0E`（y 142→837） | 宽度自适应 | 正方角，紧贴左侧/底部 |
| 控制栏高 | 159 px（838→997） | **112** | 0.695×159=110.5 |
| 控制栏上行（进度）中心 | y=877 ⇒ 距栏顶 39 | **28 高的行** | |
| 控制栏下行（按钮）中心 | y=943 ⇒ 距栏顶 105 | **56 高的行** | |
| 进度轨道 | 8 px 高，y=877，x 205→约 1240 | **6 px 高** | 已播段为亮色 |
| 进度滑块 | 直径 18–20，实测 `#404042` 圆 | **12** | |
| 播放按钮 | 直径 66（y 910→976），圆心 (234,943) | **44** | 440.695×66=45.9 |
| 按钮组间距 | 中心 150/234/316/393/468 ⇒ 间距 78~84 | **间距 8，图标 22** | |
| 列表条目高 | 68（y 231→299） | **44** | 0.695×68=47 |
| 条目间距 | ≈7 | **6** | |
| 条目圆角 | ≈14 | **8** | |
| 条目左右内边距 | 20 | **14** | |

### 2.2 颜色（实测 → 采纳令牌）

| 令牌 | 实测 | 采纳值 | 采样点 |
|---|---|---|---|
| `bgWindow` | `#1A1A1C` / `#19191B` | `#1A1A1C` | 视频与侧栏之间的 gutter (1370,265) |
| `bgTitleBar` | `#222224` | `#222224` | (600,100) |
| `bgSidePanel` | `#28282A` / `#29292B` | `#28282A` | (1500,700) |
| `bgControlBar` | `#242426` / `#252527` | `#242426` | (900,975) |
| `bgVideo` | `#0E0E0E` | `#0E0E0E` | (600,600) |
| `bgItem` | `#1D1D1F` / `#1E1E20` | `#1F1F21` | (1660,345) |
| `bgItemActive` | `#CECED0` / `#D0CED1` | `#CFCFD1` | (1660,265) |
| `textItemActive` | 深色字（≈`#1F1F21`） | `#1F1F21` | 高亮条目文字 |
| `border` | `#2C2D2F` / `#333335` | `#2B2C2F` | 窗口外缘 x=91 |
| `divider` | `#2D2D2D` | `#2D2D2D` | 控制栏顶边 y=839 |
| `trackIdle` | `#3A3A3C`（低于阈值区） | `#3A3A3C` | 未播进度 |
| `trackPlayed` | `#FFFFFF`/`#F2F2F4` | `#F2F3F5` | (300,877) |
| `handle` | `#FFFFFF` | `#FFFFFF` | 进度滑块 |
| `btnPillBg` | `#3A3A3C`（播放圆底灰度 50–60） | `#3A3A3C` | (234,915) |
| `iconIdle` | `#C9C9CB` | `#C9C9CB` | 控制栏图标 |
| `textPrimary` | `#E8E8EA` | `#E8E8EA` | 条目文字 |
| `textSecondary` | `#9A9A9C` | `#9A9A9C` | 时间标签 |

> 稿里**没有任何强调色**（除品牌 Logo），整套 UI 是中性灰阶——这点很重要：不要擅自加蓝，否则「按稿改」就变成「二次设计」。唯一允许的彩色是 Logo 的蓝青渐变与关闭按钮 hover 红 `#E8112D`。

### 2.3 Logo 量化（稿内 1824×1824，映射到 viewBox 0 0 1000 1000，系数 0.5482）

| 元素 | 实测 | viewBox |
|---|---|---|
| 圆角方形 | 铺满整张 1824，圆角 r=193（**10.6%**，不是 18–20%） | `rect 0,0,1000,1000 rx=106` |
| 底渐变 | 右上 `#4F5A6C`→中 `#1B2534`→左下 `#08121A`（对角） | 45° 线性三段 |
| 环中心 | (900,890) | (493,488) |
| 环外径 | 926–931 | r=254 |
| 环厚 | 166（=外径 17.9%） | 91（内 r=163） |
| 缺口角度 | 极坐标实测：33°–66°（屏幕坐标，0°=3 点方向顺时针） | `stroke-dasharray` 或两段 arc |
| 环上色 | 左上 `#143676`、顶 `#1960A2`、右 `#48E1EB`、下 `#2189C6` | 需用 2 段渐变拼（SVG 无锥形渐变） |
| H | 白 `#FBFBFD`，宽 ≈300、高 ≈260、字干粗 ≈45 | 164×143，**用 path 画（两竖+横杠），不要依赖字体** |
| 银色斜线 | 从环内右下 (≈1120,1150) 甩到 (≈1400,1400)，色 `#E6E9ED`→`#8E96A0`→边 `#4A525C` | path + 线性渐变 |

---

## 3. 实现方案与关键技术决策（逐条回答风险点）

### 3.1 图标体系：为什么不能用 SVG 资源，最终怎么做

**实测结论（决定性）**：

```
.local-deps/compat227/root/usr/lib/x86_64-linux-gnu/  →  libQt5Core/Gui/Widgets/Network/Xml/PrintSupport/...
                                                          没有 libQt5Svg
qt5/plugins/imageformats/                             →  libqgif / libqico / libqjpeg （PNG 编译进 QtGui，无插件）
```

1. **交付 Qt 5.9.5 不含 QtSvg 模块** → `QSvgRenderer` 编译期不可用，`resources/icons/*.svg + QIcon(":/x.svg")` 这条路在交付包里必然失败（`QIcon` 会尝试 qsvg 图片插件，插件不存在 → 空图标）。
2. 同理，包里也不会有 `qsvg` 图片格式插件 → **任何** SVG 图标方案都作废。
3. 本机也没有 `rsvg-convert` / `inkscape` / `cairosvg` / `soffice`（§3.5 同源结论）→ 构建期把 SVG 光栅化成 PNG 也不可行。

**方案：`IconFactory` 纯代码矢量绘制**

- 新增 `src/ui/IconFactory.cpp`：一个 `enum class Glyph`（约 22 个值）+ `paintGlyph(QPainter&, Glyph, QRectF, QColor)`。每个 glyph 用 `QPainterPath` 描述（24×24 设计网格，`painter.scale(px/24)`），只用 `moveTo/lineTo/arcTo/cubicTo`，不用字体、不用资源文件、不用 SVG。
- 着色：`IconFactory::icon(glyph, px, idle, hover, on)` 内部 `QIcon` 装三张 pixmap：
  ```
  icon.addPixmap(pm(idle ), QIcon::Normal);
  icon.addPixmap(pm(hover), QIcon::Active);   // QAbstractButton 悬停自动用它
  icon.addPixmap(pm(on   ), QIcon::Selected); // checkable 打开态
  ```
  Qt 5.9 的 `QAbstractButton`/`QToolButton` 在 `QStyle` 里按 `underMouse()` 取 `QIcon::Active` —— 不需要 QSS 也能有 hover 变色。
- 缓存：`static QHash<quint64, QIcon> sCache`，key = `glyph<<40 | mode<<32 | px<<16 | color.rgba()`。避免每帧重建 pixmap。
- HiDPI：`pm.setDevicePixelRatio(dpr)`，`px` 用逻辑像素（设计值 16/20/22/44），DPR 由 `QApplication::desktop()->devicePixelRatio()` 取（Qt 5.9 无 `QGuiApplication::devicePixelRatio()`，用 `QScreen`）。
- **不再需要 `resources.qrc` 装图标**；qrc 只装 `theme.qss`（可选）与 `hqvplayer.svg`（打包用，不参与渲染）。

### 3.2 无边框 + 圆角：kare/ukui 下到底怎么才不出黑角

三种候选与取舍：

| 方案 | 有无合成器都成立? | 能裁掉子控件方角? | 结论 |
|---|---|---|---|
| A. `WA_TranslucentBackground` + 自绘圆角 | ✗ 无合成器时 X11 无 ARGB visual → 透明区变**黑角**（正是担心的坑） | ✗ 原生子窗口会画方角覆盖圆角 | 只能当增强项 |
| B. `QWidget::setMask(QRegion)`（X Shape Bounding） | ✔ | ✔ **父窗 bounding shape 会裁剪整棵子窗口树** | **主方案** |
| C. 只给各子控件自己加 `border-radius` | — | 部分 | 不解决问题的根（角落露出的是父窗底色） |

**最终方案（分级降级）**

```cpp
// FramelessWindow 构造
setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
setAttribute(Qt::WA_TranslucentBackground, wantTranslucent);  // 仅 Plan B
```

- **Plan A（默认，永远可用）**：不透明窗口 + `applyShape()`：`QPainterPath` 圆角矩形 → `path.toFillPolygon().toPolygon()` → `QRegion` → `setMask()`。
  - 最大化/全屏时：`setMask(QRegion())`（清空 → 变直角铺满）。
  - 圆角边缘是 1 px 硬边（无抗锯齿）。16 px 圆角下视觉可接受；这是**明知取舍**，换来的是「任何环境都不会出现黑角/方角」。
- **Plan B（可选增强，`XC_UI_TRANSLUCENT=1` 或检测到 alpha visual 自动开启）**：
  - `show()` 之后读 `windowHandle()->format().alphaBufferSize() > 0` 判定平台是否给了 ARGB visual；给了才走透明路线（自绘抗锯齿圆角 + 可选外阴影 18 px 边距），此时**不设 mask**。
  - 没给（kare 容器里常见）→ 立刻 `setAttribute(WA_TranslucentBackground,false)` + 走 Plan A。
- 阴影：只在 Plan B 生效；Plan A 只用 1 px 边框。理由：不透明窗口画「假阴影」会变成一圈灰边，比没有更丑。
- 性能配套：`VideoSurface` 与各不透明区块一律 `setAttribute(Qt::WA_OpaquePaintEvent, true)`，避免 Qt 在每一帧先把父背景刷一遍（60 fps 下差别很明显）。Plan B 的整窗 ARGB 会让合成器每帧做一次合成，实测若不达标（>15% CPU 增量）就把 Plan B 关掉，只留 Plan A。

### 3.3 拖动、缩放、双击最大化（Qt 5.9 的实测结论）

**`QWindow::startSystemMove()` 在 Qt 5.9.5 里不存在**——实测：

```
$ grep -rln "startSystemMove\|startSystemResize" .local-deps/compat227/root/usr/include/x86_64-linux-gnu/qt5
(无任何输出)
```

（该方法在 Qt 5.10 引入，5.15 才在 xcb 上完整支持；5.9 既没有符号也没有实现。）因此：

- **拖动**：`TitleBar::mousePressEvent` 记录 `m_pressGlobal = event->globalPos()`，向 `FramelessWindow` 发 `titleDragRequested(globalPos)`；`FramelessWindow` 记下 `m_dragOffset = globalPos - frameGeometry().topLeft()`，随后在 `MouseMove`（事件过滤器统一入口）里 `move(globalPos - m_dragOffset)`。`MouseRelease` 结束。
  - **不**用 `QCursor::setPos`（会带来抖动的 X11 warp）。
  - 拖动阈值 3 px，避免双击时先移动 1 px 导致双击判定失效。
- **边缘/四角缩放**：`edgeAt(point)` 做 8 段判定，命中带宽 `kResizeBand = 6 px`（可用 `XC_UI_RESIZE_BAND` 覆盖，0 = 关闭）：
  ```
  角 12×12 优先（先判四角，再判四边）
  缩放时保存 m_resizeStartRect + m_resizeStartGlobal，move/resize 时按边做最小尺寸钳制(min 640×400)
  ```
- **为什么一定挂在 `qApp` 的 eventFilter 上**：ukui/`QT_QPA_PLATFORMTHEME=ukui` 下控件可能是独立原生 X 窗口（0.5.2 已踩过：视频区有自己 933×591 的 X 窗口）。窗口底边正好被控制栏覆盖，如果只在 `FramelessWindow::mousePressEvent` 里判定，把手放在底边时按下的其实是 ControlBar 的 X 窗口，**底边永远拉不动**。`qApp` 过滤器在事件投给任何子控件之前收到 → 统一拦截：
  ```cpp
  bool FramelessWindow::eventFilter(QObject* w, QEvent* e) {
      if (!isActiveWindow()) return QMainWindow::eventFilter(w,e);   // 非活动窗不抢
      const auto* me = dynamic_cast<QMouseEvent*>(e);  // 只处理 Press/Move/Release
      ...
      if (me->type()==QEvent::MouseButtonPress && edgeAt(mapFromGlobal(me->globalPos()))!=Edge::None
          && !insideTitleButton(me->globalPos())) { beginResize(...); return true; }
      if (resizing_) { onResizeMove(me->globalPos()); return true; }
  }
  ```
  - 白名单：按下点落在 `QAbstractButton`/`QSlider`/带 `xcNoDrag` 属性的控件上时**不**进入拖动/缩放（否则点按钮会拖动窗口）。判定方式：`w` 是 `QWidget*` 且 `qobject_cast<QAbstractButton*>(w) || w->property("xcNoDrag").toBool()`，或者该控件的祖先链里存在这些控件。
- **双击标题栏**：`TitleBar::mouseDoubleClickEvent` → `toggleMaximize()`。
- **光标**：进入边缘带时对 `watched` 控件 `setCursor(SizeFDiagCursor/...)`，离开时恢复 `ArrowCursor`（记住上一次 set 过的指针，只改自己改过的那一个，避免污染其它控件）。这是 ukui 原生子窗口下唯一稳的写法。
- **最大化**：`showMaximized()`；`changeEvent(WindowStateChange)` 里：
  - 最大化：`setCornerRadius(0)`, `applyShape()`（清 mask）, 禁用缩放带, `TitleBar::setMaximizedState(true)`（图标换「还原」）。
  - 还原：恢复 radius 与 mask。
  - **防御**：某些 WM 在 frameless 下会拒绝 `_NET_WM_STATE_MAXIMIZED`。`showMaximized()` 后接 `QTimer::singleShot(0, ...)` 检查 `!isMaximized()` → 回退 `setGeometry(screen()->availableGeometry())` 并置 `m_fakeMaximized=true`（下次点击还原到保存的 `normalGeometry()`）。
- **关闭/最小化**：`close()` / `showMinimized()`；关闭前走既有 `~MainWindow` 的清理（停 timer、`surface_->clearMedia()`）。

### 3.4 中央「打开媒体文件」按钮的显隐

沿用 0.5.2 的「兄弟控件 + 手工居中 + raise」机制（已被验证在 ukui 原生子窗口下可见），只改样式与可见规则：

```
可见 = (!hasMedia) || paused || ended      // 有媒体且正在播 → 隐藏
      && !dropHintActive && !isFullScreen() && !isMiniMode
```
- 由 `MainWindow::setPlaying(bool)` 与 `applyVideoSource()` 两处收口（现在 `setPlaying` 里已有 `centerOpenButton_->setVisible(!playing)`，扩展成 `updateCenterOpenButton()` 单函数）。
- 暂停时显示，但透明度降一档（`#3A3A3C` → `rgba(58,58,60,0.78)`），避免挡住画面观感。

### 3.5 Logo 矢量重绘与桌面图标 PNG

**问题**：本机没有任何 SVG 光栅化工具，且交付 Qt 无 QtSvg。因此「SVG 文件」只能是**设计真源/文档**，不能是构建输入。

**方案：一份代码，两个产物**

1. `src/brand/LogoArt.cpp`（纯 QtGui，不用 QtWidgets）：
   ```cpp
   namespace xc::brand {
     void paintLogo(QPainter& p, const QRectF& rect, bool withTile);  // 圆角底+渐变环+白H+银斜线
     QPixmap renderLogo(int px, bool withTile);                        // 供窗口图标/关于框
   }
   ```
   实现要点（对应 §2.3 数值）：
   - 底：`QLinearGradient` 90°→45°，`#4F5A6C → #1B2534 → #08121A`；圆角 `rect.width()*0.106`。
   - 环：`QPainterPath::arcMoveTo/arcTo` 画「外圆 + 内圆反向」形成环带（`path.setFillRule(Qt::OddEvenFill)`）。缺口用「起止角 33°→66°」直接不画，比 dasharray 简单且精确。
   - 环渐变：单个 `QLinearGradient`（左上→右下）`#143676 → #1A5C9E → #2490CC → #3EDCE4 → #48E1EB`，再叠一条下半段 arc（100°–170°）用 `#279AD0`、`CompositionMode_SourceOver`、opacity 0.55 压回中蓝 —— 用两个可验证的角度采样点来验收（右 0°≈`#48E1EB`，下 90°≈`#2189C6`）。
   - H：三条 `QPainterPath` 矩形（左竖/右竖/横杠），**完全不用字体**（避免目标机没装对应无衬线字体时 logo 变形）。
   - 银斜线：`QPainterPath` 四边形（略带弧度）+ 线性渐变 `#E6E9ED→#8E96A0`，下缘一条 `#4A525C` 1.2 px 描边模拟立体感。
   - 水印：稿上右下角的「豆包AI生成」是 JPEG 水印，**重绘天然没有**，不要复刻。
2. `tools/gen-icons.sh` + `tools/gen-icons/`（一个小 Qt console 目标 `hqvplayer-icon-gen`）：
   - 调 `brand::renderLogo(px, true)`，输出
     `resources/icons/app/hqvplayer-{16,24,32,48,64,128,256,512}.png`
   - **由工程师在开发机跑一次，PNG 提交进仓库**；构建期不跑（避免给 `kylin-build.sh`/`compat227-build.sh` 加依赖）。`tools/gen-icons.sh` 只服务再生成。
   - 目标机只需 PNG 支持，而 **PNG 是编译进 QtGui 的**（`imageformats/` 里没有 qpng 插件即为证据）→ 安全。
3. 打包：`hicolor/scalable/apps/hqvplayer.svg`（用新 logo 覆盖旧占位三角）+ `hicolor/{16..256}x{..}/apps/hqvplayer.png` 全装；`.desktop` 保持 `Icon=hqvplayer`（主题查找优先 PNG）。
4. `MimeRegistrar::resolveIconValue()` 顺序改为：kare PNG(128) → 系统 PNG(128) → kare SVG → 系统 SVG（保持旧兜底）。

### 3.6 QSS 令牌集中管理

- `src/ui/Theme.cpp` + `include/xinchuang/ui/Theme.hpp`：`struct ThemeTokens`（颜色 + 尺寸 + 字号 + 圆角，见 §7），`Theme::install(QApplication*)` 做：
  ```
  qss = read(":/theme/theme.qss")  (失败则读 $XC_THEME_PATH 或源码树路径)
  for each token: qss.replace("@bgPanel", "#28282A") ...
  qApp->setStyleSheet(qss)
  ```
- 为什么不用分散的 `setStyleSheet`：0.5.2 已经在 3 个文件里各写一份样式，改一次主色要改三处并且互相覆盖（`QWidget{background}` 会把子控件刷成同一色）。单文件 + `objectName` 选择器是唯一可控的做法。
- **Qt 5.9 QSS 子集硬约束（写进注释，禁止使用）**：`box-shadow` / `transform` / `filter` / `backdrop-filter` / `::before` / `::after` / CSS 变量 / `transition`。允许：`border-radius`、`qlineargradient`、`rgba()`、`[prop="v"]` 属性选择器、`border-*-radius`。
- **坑1**：自定义 `QWidget` 子类（`TitleBar`/`SidePanel`/`ControlBar`）要 QSS 背景/圆角生效，必须 `setAttribute(Qt::WA_StyledBackground, true)`，否则 QSS 的 `background/border-radius` 被忽略。
- **坑2**：`QListWidget::item` 的圆角在 5.9 下由 style 计算，图标+文字的内边距无法精确控制 → **条目改用 `QStyledItemDelegate` 自绘**（`PlaylistItemDelegate`），QSS 只管滚动条与背景。
- **坑3**：`QSlider` 的 knob 用 `margin: -4px 0` 靠负边距顶出；`sub-page` 作为「已播」色。
- 关闭按钮 hover 红：`QToolButton#winClose:hover { background:#E8112D; }`（不是设计稿上的白，但属常规约定，会在验收里注明）。

### 3.7 布局过渡：改前 → 改后

```
【改前】
QMainWindow（系统标题栏，不可自绘）
└─ centralWidget → QVBoxLayout
   └─ QSplitter
      ├─ leftPane → QVBoxLayout[ VideoSurface(stretch1), centerOpenButton(浮动), lyrics(浮动), PlayerControlBar ]
      └─ QTabWidget[ PlaylistWidget, DirectoryBrowserWidget ]
   + QStatusBar

【改后】
FramelessWindow(QMainWindow, FramelessWindowHint, mask 圆角 16)
└─ centralWidget → QVBoxLayout(margins 1,1,1,1)      ← 1px 边框由 FramelessWindow::paintEvent 画
   ├─ TitleBar(h=44)  [ HQvPlayer ................  _  □  ✕ ]
   └─ QSplitter(H, handleWidth=10, 透明 handle 露出 bgWindow=#1A1A1C)
      ├─ leftColumn → QVBoxLayout(spacing 0)
      │  ├─ VideoStage(QWidget, 自身 QVBoxLayout)
      │  │  ├─ VideoSurface        #0E0E0E, WA_OpaquePaintEvent, 自带 dropHint + toast + 中央按钮
      │  │  └─ (centerOpenButton / lyricsWidget 为 VideoStage 的浮动子控件，手工定位 + raise)
      │  └─ PlayerControlBar(h=112)
      │     ├─ row1: [00:00] [====SeekSlider====] [00:00]
      │     └─ row2: [⏮|][▶][|⏭]  [◀◀][▶▶]  ......  [🔊][====vol====] [1.0x] [1080P] [⛶][▤][⧉][⋯]
      └─ SidePanel(margins 0,8,8,8) → 圆角卡片 #28282A r=10
         ├─ PanelHeader: [播放列表] [⌸浏览] ......... [+ 添加文件]
         └─ QStackedWidget[ PlaylistWidget(自绘 delegate), DirectoryBrowserWidget ]
```
- `QSplitter` 保留（面板可拖宽），但 handle 宽 10 px、样式透明 → 视觉上就是设计稿里的 gutter。
- `QStatusBar` 删除，`StatusBar` 类删除，改为 `VideoSurface::showToast()`。

### 3.8 播放列表「当前播放」高亮

- `PlaylistWidget` 继承 `QListWidget` 不变（保住 dnd_probe 与拖放逻辑），新增：
  - `setPlayingPath(const QString&)` / `QString playingPath() const`
  - `bool selectNext()/selectPrev()`（返回是否有变化）
  - 每个 item 的 `Qt::UserRole` 存绝对路径（现在是否存了需要工程师确认，若无则补）
- 高亮用 delegate 颜色（`itemBg` / `itemActiveBg` + 对应字色），**不用 selection**：selection 会被键盘导航改变，造成「高亮跟着光标走」的错觉。delegate 里按 `path == playingPath()` 决定配色。

### 3.9 「⋯」更多菜单收纳三个既有功能

`ControlBar` 末尾 `QToolButton(#moreButton)` + `QMenu`：
```
停止播放   (■ 原 stopButton)
截图保存   (▣ 原 snapshotButton)
批量抽帧…  (▤ 原 batchButton)
```
- 三个回调原样保留 `MainWindow::takeSnapshot()` / `batchAll()` / `stopPlayback()`，**功能一个不丢**。
- `QMenu` 用 QSS 改深色（`QMenu::item:selected{background:#3A3A3C}`）；5.9 下必须同时设 `QMenu{background:...; border:...}`，否则会出现原生白边（0.5.2 在 `QComboBox` 上踩过同一坑，`PlayerControlBar.cpp:125` 有注释）。
- 菜单弹在按钮**上方**（位图在窗口底部，向下弹会出屏）：`menu->exec(mapToGlobal(QPoint(0, -menu->sizeHint().height())))`。

---

## 4. 文件清单

### 4.1 新增

| 路径 | 内容 |
|---|---|
| `include/xinchuang/ui/Theme.hpp` | `ThemeTokens` + `Theme` 静态接口 |
| `src/ui/Theme.cpp` | 令牌表、qss 读取与 `@token` 替换、字体族探测 |
| `resources/theme/theme.qss` | 全部 QSS（只含 `@token` 占位，不含硬编码色） |
| `resources/resources.qrc` | 仅装 `theme/theme.qss`、`brand/hqvplayer.svg` |
| `resources/brand/hqvplayer.svg` | Logo 矢量真源（文档/打包用，运行时不读） |
| `include/xinchuang/brand/LogoArt.hpp` | `paintLogo / renderLogo` |
| `src/brand/LogoArt.cpp` | Logo 程序化绘制（P0 的唯一实现） |
| `include/xinchuang/ui/FramelessWindow.hpp` | 无边框窗口（圆角/mask/拖动/8 向缩放/最大化） |
| `src/ui/FramelessWindow.cpp` | 同上实现（含 `qApp` eventFilter 主体） |
| `include/xinchuang/ui/TitleBar.hpp` | 自绘标题栏（标题 + 3 窗口按钮 + 拖动信号） |
| `src/ui/TitleBar.cpp` | 同上（`QPainter` 画标题与图标，hover 态） |
| `include/xinchuang/ui/IconFactory.hpp` | `enum class Glyph` + `icon()/pixmap()/paintGlyph()` |
| `src/ui/IconFactory.cpp` | 22 个 glyph 的 QPainterPath 定义 + 缓存 |
| `include/xinchuang/ui/SeekSlider.hpp` | 进度条（点击定位、拖拽、hover） |
| `src/ui/SeekSlider.cpp` | 同上 |
| `include/xinchuang/ui/SidePanel.hpp` | 右侧圆角卡片容器 + 头部 + QStackedWidget |
| `src/ui/SidePanel.cpp` | 同上 |
| `include/xinchuang/ui/PlaylistItemDelegate.hpp` | 列表条目自绘 delegate |
| `src/ui/PlaylistItemDelegate.cpp` | 同上（圆角底 + 文件图标 + 单行省略） |
| `resources/icons/app/hqvplayer-{16,24,32,48,64,128,256,512}.png` | 桌面图标（由 `tools/gen-icons.sh` 一次生成后提交） |
| `tools/gen-icons.sh` + `tools/gen-icons/main.cpp` | 图标再生成工具（不随包、不参与默认构建） |
| `tools/ui-verify-0.6.0.sh` | 验收脚本：截图 + 定点取色 + 行为断言清单 |
| `docs/architecture/ui-0.6.0-class-diagram.mermaid` | 本文件类图 |
| `docs/architecture/ui-0.6.0-sequence-diagram.mermaid` | 本文件时序图 |

### 4.2 修改

| 路径 | 改动 |
|---|---|
| `CMakeLists.txt` | `set(CMAKE_AUTORCC ON)`；`resources/resources.qrc` 加入 `hqvplayer` 目标；`src/brand/LogoArt.cpp` 加入 `xc_ui`；新增可选目标 `hqvplayer-icon-gen`（`XC_BUILD_ICON_TOOL`，默认 OFF） |
| `src/app/main.cpp` | `Theme::install(&application)`；`QApplication::setWindowIcon(brand::renderLogo(64))`；`setOrganizationName` |
| `src/ui/MainWindow.cpp` | 重写装配与布局、控制条回调接线、`updateCenterOpenButton()`、`notify()`、`toggleMiniMode()`、`stepFrame()`、`playPrev/NextItem()`、`updateResolutionBadge()`、删除 `kAppStyle`/`StatusBar` |
| `include/xinchuang/ui/MainWindow.hpp` | 成员替换（`titleBar_`/`stage_`/`sidePanel_`/`controlBar_`），删除 `statusBarWidget_`，新增私有方法 |
| `include/xinchuang/ui/PlayerControlBar.hpp` `src/ui/PlayerControlBar.cpp` | **整体重写**（新 12 键布局 + 回调结构体），保留 `setCallbacks` 兼容重载或直接迁移调用点 |
| `include/xinchuang/ui/PlaylistWidget.hpp` `src/ui/PlaylistWidget.cpp` | 加 `setPlayingPath/selectNext/selectPrev`、delegate、去掉自带白底样式 |
| `include/xinchuang/ui/VideoSurface.hpp` `src/ui/VideoSurface.cpp` | 加 `showToast()/clearToast()`（paintEvent 内绘制）、背景改 `#0E0E0E`、`WA_OpaquePaintEvent` |
| `include/xinchuang/ui/StatusBar.hpp` `src/ui/StatusBar.cpp` | **删除**（其 `showStatus` 调用点改 `notify()`） |
| `src/app/MimeRegistrar.cpp` | `resolveIconValue()` 优先 PNG 路径（见 §3.5.4） |
| `tools/kylin-package.sh` | `PKG_VERSION="0.6.0"`；新 logo SVG；安装 PNG 序列；`Comment` 文案 |
| `src/ui/LyricsWidget.cpp` | 仅调色（对齐 `textPrimary`/`itemActiveBg`），不改行为 |
| `src/ui/DirectoryBrowserWidget.cpp` | 仅调色（去掉旧灰蓝），无行为改动 |
| `tests/qt/dnd_probe.cpp` | 确认仍能 `findChild("videoSurface"/"playlistWidget")`；必要时补 `QApplication::processEvents` 等窗口 mask 生效 |

---

## 5. 数据结构与接口

### 5.1 新增类头文件签名（要点）

```cpp
// include/xinchuang/ui/Theme.hpp
namespace xc::ui {
struct ThemeTokens {
    QColor bgWindow, bgTitleBar, bgSidePanel, bgControlBar, bgVideo;
    QColor bgItem, bgItemActive, textItem, textItemActive;
    QColor textPrimary, textSecondary, textMuted;
    QColor border, divider, trackIdle, trackPlayed, handle;
    QColor iconIdle, iconHover, btnPill, btnPillHover, closeHover;
    QColor openBtnBg, openBtnText, badgeBg, badgeText;
    int    windowRadius      = 16;
    int    panelRadius       = 10;
    int    itemRadius        = 8;
    int    titleBarHeight    = 44;
    int    controlBarHeight  = 112;
    int    sidePanelWidth    = 300;
    int    resizeBand        = 6;
    int    iconSizeSmall     = 16;
    int    iconSizeNormal    = 20;
    int    iconSizeControl   = 22;
    int    playButtonSize    = 44;
    int    itemHeight        = 44;
    int    fontSizeTitle     = 15;
    int    fontSizeBody      = 13;
    int    fontSizeSmall     = 11;
    QString fontFamily;                 // 运行时探测（Noto Sans CJK SC → WenQuanYi → DejaVu）
};
class Theme {
public:
    static const ThemeTokens& tokens();
    static void install(QApplication* app);   // 读 qss + 替换 @token + setStyleSheet
    static QString styleSheet();              // 纯函数，可被自测直接断言
    static QColor color(const char* tokenName); // "@bgPanel" → QColor
};
}  // namespace xc::ui
```

```cpp
// include/xinchuang/brand/LogoArt.hpp
namespace xc::brand {
void   paintLogo(QPainter& painter, const QRectF& rect, bool withTile = true);
QPixmap renderLogo(int px, bool withTile = true);   // 需 QGuiApplication 已存在
}  // namespace xc::brand
```

```cpp
// include/xinchuang/ui/IconFactory.hpp
namespace xc::ui {
enum class Glyph {
    PrevFrame, Play, Pause, NextFrame, PrevItem, NextItem,
    VolumeHigh, VolumeLow, VolumeMute,
    FullscreenEnter, FullscreenExit, Playlist, Pip, More,
    Folder, AddFile, FileEntry, ChevronDown,
    WinMinimize, WinMaximize, WinRestore, WinClose
};
class IconFactory {
public:
    // idle/hover/on 三态各画一张 pixmap 装进 QIcon（QIcon::Normal/Active/Selected）
    static QIcon   icon(Glyph g, int px, const QColor& idle,
                        const QColor& hover, const QColor& on);
    static QPixmap pixmap(Glyph g, int px, const QColor& color, qreal dpr = 1.0);
    static void    paintGlyph(QPainter& p, Glyph g, const QRectF& box, const QColor& c);
};
}  // namespace xc::ui
```

```cpp
// include/xinchuang/ui/FramelessWindow.hpp
namespace xc::ui {
class FramelessWindow : public QMainWindow {
    Q_OBJECT
public:
    enum class Edge { None, Left, Right, Top, Bottom,
                      TopLeft, TopRight, BottomLeft, BottomRight };
    explicit FramelessWindow(QWidget* parent = nullptr);   // 设 flags/mask/属性
    ~FramelessWindow() override;

    void setCornerRadius(int px);        // 0 = 直角（最大化用）
    void setResizeBand(int px);
    void setTitleBar(QWidget* bar);      // 记录可拖动区
    bool isMiniMode() const;
    void setMiniMode(bool on);           // 画中画：缩小 + 置顶 + 隐藏标题栏/面板/控制条

public slots:
    void toggleMaximize();               // 最大化/还原（含 WM 拒绝时的 fallback）
    void beginTitleDrag(const QPoint& globalPos);

signals:
    void maximizeChanged(bool maximized);
    void miniModeChanged(bool on);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;  // 装在 qApp 上
    void paintEvent(QPaintEvent*) override;      // 1px 边框 / Plan B 圆角抗锯齿
    void changeEvent(QEvent*) override;          // WindowStateChange → 圆角与 mask
    void showEvent(QShowEvent*) override;        // 首次 show 后探测 alpha visual
    void resizeEvent(QResizeEvent*) override;    // 重新 applyShape
private:
    Edge edgeAt(const QPoint& local) const;
    void applyShape();                            // QRegion 圆角 → setMask
    void beginResize(Edge e, const QPoint& g);
    void onResizeMove(const QPoint& g);
    void endResize();
    void updateEdgeCursor(QWidget* w, const QPoint& local);

    QWidget* titleBar_ = nullptr;
    int  radius_ = 16, band_ = 6;
    bool translucent_ = false, fakeMaximized_ = false;
    Edge resizing_ = Edge::None;
    QRect normalGeom_, resizeStartRect_;
    QPoint dragOffset_, resizeStartGlobal_;
    QPointer<QWidget> cursorOwner_;
};
}  // namespace xc::ui
```

```cpp
// include/xinchuang/ui/TitleBar.hpp
namespace xc::ui {
class TitleBar : public QWidget {
    Q_OBJECT
public:
    explicit TitleBar(QWidget* parent = nullptr);
    void setTitle(const QString& text);
    void setMaximizedState(bool maximized);   // 切换 WinMaximize/WinRestore 图标
signals:
    void minimizeRequested();
    void maximizeRequested();
    void closeRequested();
    void dragRequested(const QPoint& globalPos);   // 交给 FramelessWindow
protected:
    void paintEvent(QPaintEvent*) override;        // 标题文字 + 3 个按钮图标 + hover 底色
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
private:
    QRect buttonRect(int index) const;             // 0=min 1=max 2=close
    int hoverIndex_ = -1;
    bool maximized_ = false;
    QString title_;
};
}  // namespace xc::ui
```

```cpp
// include/xinchuang/ui/PlayerControlBar.hpp（重写）
namespace xc::ui {
class PlayerControlBar : public QWidget {
    Q_OBJECT
public:
    struct Callbacks {
        std::function<void()>        onPrevFrame, onTogglePlayPause, onNextFrame;
        std::function<void()>        onPrevItem, onNextItem;
        std::function<void(double)>  onSeek;        // 绝对秒
        std::function<void(double)>  onSeekBy;      // 相对秒（帧步进用 ±1/fps）
        std::function<void(int)>     onVolume;      // 0..100
        std::function<void()>        onMute;
        std::function<void(double)>  onSpeed;
        std::function<void()>        onFullscreen, onTogglePlaylist, onPip;
        std::function<void()>        onResolutionInfo;
        std::function<void()>        onStop, onSnapshot, onBatch;  // 「⋯」菜单
    };
    explicit PlayerControlBar(QWidget* parent = nullptr);
    void setCallbacks(Callbacks cb);

    void setPlayingState(bool playing);
    void setFullscreenState(bool fullscreen);
    void setPlaylistVisibleState(bool visible);
    void setPipState(bool on);
    void setSpeedLabel(double speed);        // 1.0x
    void setVolumeValue(int v);
    void setResolutionText(const QString&);  // "1080P" / "音频" / "--"
    void updatePosition(double pos, double dur);
signals:
    void resolutionLabelClicked();
private:
    SeekSlider*  seek_ = nullptr;
    QToolButton *prevFrame_, *play_, *nextFrame_, *prevItem_, *nextItem_,
                *mute_, *speed_, *resolution_, *fullscreen_, *playlist_,
                *pip_, *more_ = nullptr;
    QSlider*     volume_ = nullptr;
    QLabel      *timeCur_, *timeTotal_ = nullptr;
    QMenu       *moreMenu_ = nullptr, *speedMenu_ = nullptr;
    bool playing_ = false, fullscreen_ = false, pip_ = false;
    Callbacks cb_;
};
}  // namespace xc::ui
```

```cpp
// include/xinchuang/ui/SidePanel.hpp
namespace xc::ui {
class SidePanel : public QWidget {
    Q_OBJECT
public:
    enum class View { Playlist, Browser };
    explicit SidePanel(QWidget* parent = nullptr);
    void setHeaderTitle(const QString& text);
    void setView(View view);          // 切换 QStackedWidget 页 + 头部按钮语义
    View view() const;
    void setPlaylistWidget(PlaylistWidget*);
    void setBrowserWidget(DirectoryBrowserWidget*);
signals:
    void addFileRequested();
    void viewToggleRequested();
private:
    QLabel* title_ = nullptr;
    QToolButton *browseBtn_, *addBtn_ = nullptr;
    QStackedWidget* stack_ = nullptr;
};
}  // namespace xc::ui
```

```cpp
// include/xinchuang/ui/PlaylistItemDelegate.hpp
namespace xc::ui {
class PlaylistItemDelegate : public QStyledItemDelegate {
public:
    explicit PlaylistItemDelegate(QObject* parent = nullptr);
    void setPlayingPath(const QString& path);
    void setSelectedPath(const QString& path);      // 键盘导航态（轻描边，不填充）
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override;
    void paint(QPainter*, const QStyleOptionViewItem&, const QModelIndex&) const override;
private:
    QString playingPath_, selectedPath_;
};
}  // namespace xc::ui
```

```cpp
// include/xinchuang/ui/VideoSurface.hpp（增量）
class VideoSurface : public QWidget {
    // ... 既有接口不变 ...
public:
    void showToast(const QString& text, int timeoutMs = 4000);  // 左下角药丸，自动消失
    void clearToast();
    void setOpenButtonHintVisible(bool v);   // 供 MainWindow 协调叠层互斥
private:
    void paintToast(QPainter*);
    QString toastText_;
    QTimer*  toastTimer_ = nullptr;
};
```

### 5.2 类图

见 `docs/architecture/ui-0.6.0-class-diagram.mermaid`（同内容内嵌；时序图见 `ui-0.6.0-seq-1..4.mermaid`）：

```mermaid
classDiagram
    direction TB

    class MainWindow {
        -TitleBar* titleBar_
        -VideoSurface* stage_
        -LyricsWidget* lyrics_
        -PlayerControlBar* controlBar_
        -SidePanel* sidePanel_
        -PlaylistWidget* playlist_
        -DirectoryBrowserWidget* browser_
        -PlaybackController~unique_ptr~ controller_
        -QTimer* positionTimer_
        -bool playing_
        -bool miniMode_
        +MainWindow(controller)
        +openFile(string)
        +onPosition(double)
        +onDuration(double)
        +onPlaybackEnded()
        +onVideoSource(string,double)
        -wireCallbacks()
        -wireControlBar()
        -playMedia(QString)
        -stepFrame(int dir)
        -playPrevItem()
        -playNextItem()
        -toggleMiniMode()
        -updateCenterOpenButton()
        -updateResolutionBadge()
        -notify(QString)
        -takeSnapshot()
        -batchExtract()
        -stopPlayback()
    }

    class FramelessWindow {
        +setCornerRadius(int)
        +setResizeBand(int)
        +setTitleBar(QWidget*)
        +setMiniMode(bool)
        +toggleMaximize()
        +beginTitleDrag(QPoint)
        #eventFilter(QObject*,QEvent*)
        #paintEvent(QPaintEvent*)
        #changeEvent(QEvent*)
        -edgeAt(QPoint) Edge
        -applyShape()
        -beginResize(Edge,QPoint)
        -onResizeMove(QPoint)
        -endResize()
    }

    class TitleBar {
        +setTitle(QString)
        +setMaximizedState(bool)
        +minimizeRequested()
        +maximizeRequested()
        +closeRequested()
        +dragRequested(QPoint)
        -buttonRect(int) QRect
    }

    class PlayerControlBar {
        +setCallbacks(Callbacks)
        +setPlayingState(bool)
        +setFullscreenState(bool)
        +setPlaylistVisibleState(bool)
        +setPipState(bool)
        +setSpeedLabel(double)
        +setVolumeValue(int)
        +setResolutionText(QString)
        +updatePosition(double,double)
    }

    class Callbacks {
        <<struct>>
        +onPrevFrame()
        +onTogglePlayPause()
        +onNextFrame()
        +onPrevItem()
        +onNextItem()
        +onSeek(double)
        +onSeekBy(double)
        +onVolume(int)
        +onMute()
        +onSpeed(double)
        +onFullscreen()
        +onTogglePlaylist()
        +onPip()
        +onStop()
        +onSnapshot()
        +onBatch()
    }

    class SeekSlider {
        +setDuration(double)
        +setPosition(double)
        +seekRequested(double)
        #mousePressEvent(QMouseEvent*)
        #mouseMoveEvent(QMouseEvent*)
    }

    class SidePanel {
        +setHeaderTitle(QString)
        +setView(View)
        +setPlaylistWidget(PlaylistWidget*)
        +setBrowserWidget(DirectoryBrowserWidget*)
        +addFileRequested()
        +viewToggleRequested()
    }

    class PlaylistWidget {
        +addFiles(QStringList)
        +removeCurrent()
        +setPlayingPath(QString)
        +playingPath() QString
        +selectNext() bool
        +selectPrev() bool
        +setActivateCallback(cb)
        +setFilesDroppedCallback(cb)
    }

    class PlaylistItemDelegate {
        +setPlayingPath(QString)
        +setSelectedPath(QString)
        +sizeHint()
        +paint()
    }

    class VideoSurface {
        +setMedia(string,double)
        +clearMedia()
        +setPaused(bool)
        +seekTo(double)
        +setDropHint(QString)
        +showToast(QString,int)
        +clearToast()
        #paintEvent(QPaintEvent*)
        -paintToast(QPainter*)
    }

    class LyricsWidget
    class DirectoryBrowserWidget

    class IconFactory {
        <<static>>
        +icon(Glyph,int,QColor,QColor,QColor) QIcon
        +pixmap(Glyph,int,QColor,qreal) QPixmap
        +paintGlyph(QPainter&,Glyph,QRectF,QColor)
    }
    class Glyph {
        <<enumeration>>
        PrevFrame
        Play
        Pause
        NextFrame
        PrevItem
        NextItem
        VolumeHigh
        VolumeMute
        FullscreenEnter
        FullscreenExit
        Playlist
        Pip
        More
        Folder
        AddFile
        FileEntry
        WinMinimize
        WinMaximize
        WinRestore
        WinClose
    }

    class Theme {
        <<static>>
        +tokens() ThemeTokens
        +install(QApplication*)
        +styleSheet() QString
        +color(const char*) QColor
    }
    class ThemeTokens {
        +QColor bgWindow
        +QColor bgSidePanel
        +QColor bgItemActive
        +int windowRadius
        +int titleBarHeight
        +int controlBarHeight
        +int itemHeight
    }
    class LogoArt {
        <<namespace>>
        +paintLogo(QPainter&,QRectF,bool)
        +renderLogo(int,bool) QPixmap
    }

    MainWindow --|> FramelessWindow
    MainWindow *-- TitleBar
    MainWindow *-- VideoSurface
    MainWindow *-- LyricsWidget
    MainWindow *-- PlayerControlBar
    MainWindow *-- SidePanel
    MainWindow *-- PlaylistWidget
    MainWindow *-- DirectoryBrowserWidget

    FramelessWindow ..> TitleBar : 拖动/缩放协同
    TitleBar ..> FramelessWindow : dragRequested

    SidePanel *-- PlaylistWidget
    SidePanel *-- DirectoryBrowserWidget
    PlaylistWidget *-- PlaylistItemDelegate

    PlayerControlBar *-- SeekSlider
    PlayerControlBar ..> Callbacks
    PlayerControlBar ..> IconFactory
    PlayerControlBar ..> Glyph

    TitleBar ..> IconFactory
    TitleBar ..> Theme
    PlaylistItemDelegate ..> IconFactory
    PlaylistItemDelegate ..> Theme
    VideoSurface ..> Theme
    MainWindow ..> LogoArt
    Theme ..> ThemeTokens
```

---

## 6. 程序调用流程

### 6.1 启动 → 装配 → 主题加载

```mermaid
sequenceDiagram
    participant M as main()
    participant Q as QApplication
    participant T as Theme
    participant W as MainWindow
    participant F as FramelessWindow
    participant TB as TitleBar
    participant CB as PlayerControlBar
    participant SP as SidePanel
    participant VS as VideoSurface

    M->>Q: QApplication(argc,argv)
    M->>M: setApplicationName("hqvplayer")
    M->>M: ensureDavMimeRegistered()
    M->>T: install(&Q)
    T->>T: 探测字体族（Noto Sans CJK SC → WenQuanYi → DejaVu）
    T->>T: styleSheet() = read(":/theme/theme.qss")
    T->>T: replace("@bgPanel","#28282A") × N 个令牌
    T->>Q: qApp->setStyleSheet(qss)
    M->>Q: setWindowIcon(brand::renderLogo(64))
    M->>W: MainWindow(controller)
    W->>F: FramelessWindow()
    F->>F: setWindowFlags(Window|FramelessWindowHint)
    F->>F: setAttribute(WA_TranslucentBackground, wantTranslucent)
    W->>TB: new TitleBar(this)
    W->>VS: new VideoSurface(stage)
    W->>CB: new PlayerControlBar(leftColumn)
    W->>SP: new SidePanel(splitter)
    W->>W: wireCallbacks(); wireControlBar()
    W->>F: setTitleBar(TB)
    W->>Q: show()
    Q-->>F: showEvent()
    F->>F: alphaBufferSize>0 ? 保持透明 : 关透明
    F->>F: applyShape()（QRegion 圆角 → setMask）
    W-->>W: QTimer::singleShot(0) → maybeAskDefaultPlayer()
```

### 6.2 一次拖动标题栏（Qt 5.9 无 startSystemMove 的手算路径）

```mermaid
sequenceDiagram
    participant U as 用户
    participant TB as TitleBar
    participant F as FramelessWindow
    participant WM as X11 WM(ukui)

    U->>TB: 在标题栏空白处按下左键
    TB->>TB: m_pressGlobal = event->globalPos()
    TB->>F: dragRequested(globalPos)
    F->>F: m_dragOffset = globalPos - frameGeometry().topLeft()
    F->>F: m_dragging = true（阈值 3px 内不移动）
    loop 每次 MouseMove（由 qApp eventFilter 统一收到）
        U->>F: MouseMove(globalPos)
        F->>F: 若 !xcNoDrag 且 |Δ|>3 → m_dragging = true
        F->>F: move(globalPos - m_dragOffset)
        F-->>WM: ConfigureRequest（X11 移动窗口）
    end
    U->>F: MouseRelease
    F->>F: m_dragging = false；若发生拖动则吞掉随后的 clicked
    note over F: 双击标题栏走 TitleBar::mouseDoubleClickEvent → F.toggleMaximize()
```

### 6.3 一次边缘缩放（含 ukui 原生子窗口的正确拦截点）

```mermaid
sequenceDiagram
    participant U as 用户
    participant APP as qApp 事件分发器
    participant F as FramelessWindow
    participant CH as 子控件(ControlBar/SidePanel/VideoSurface)

    U->>APP: 在窗口底边 6px 内 MouseButtonPress
    APP->>F: eventFilter(watched=CH, event)  // 先于子控件
    F->>F: edgeAt(mapFromGlobal(g)) = Bottom
    F->>F: 命中白名单? 若 watched 是 QAbstractButton/Slider/xcNoDrag → 放行
    F->>F: beginResize(Bottom, g); resizeStartRect_=geometry()
    F-->>APP: return true（吞掉，子控件收不到）
    loop MouseMove
        U->>APP: MouseMove(g)
        APP->>F: eventFilter()
        F->>F: h = max(minH, resizeStartRect_.h + (g.y - g0.y))
        F->>F: setGeometry(x, y, w, h); applyShape()
        F-->>APP: return true
    end
    U->>APP: MouseRelease
    APP->>F: eventFilter()
    F->>F: endResize(); 恢复光标
    F-->>APP: return true
    note over F: 移动中在边缘带 → watched->setCursor(SizeVerCursor)，离开恢复 Arrow
```

### 6.4 一次播放的 UI 状态流

```mermaid
sequenceDiagram
    participant U as 用户
    participant W as MainWindow
    participant C as PlaybackController
    participant P as PlaylistWidget
    participant CB as PlayerControlBar
    participant VS as VideoSurface
    participant S as SidePanel

    U->>W: 点击中央「+ 打开媒体文件」
    W->>W: openFilesDialog()（QFileDialog::getOpenFileNames）
    W->>P: addFiles(paths)
    P->>P: 去重入列（Qt::UserRole = 绝对路径）
    W->>W: playMedia(paths.first())
    W->>W: positionSec_=0, durationSec_=0, updateControlBar()
    W->>C: openFile(path) / openAudioFile(path)
    C-->>W: onVideoSource(proxyPath, 0)
    W->>VS: setMedia(proxyPath, 0) + setClockMode()
    W->>W: setPlaying(true)
    W->>CB: setPlayingState(true)   // ▶ → ❚❚
    W->>P: setPlayingPath(path)     // 条目变 #CFCFD1 + 深色字
    W->>W: updateCenterOpenButton() // 中央按钮隐藏
    W->>S: （列表自动滚动到当前项）
    loop 每 150ms（positionTimer_）
        W->>C: positionSec()/durationSec()
        W->>CB: updatePosition(pos,dur)  // 进度条 + 00:00/00:00
        W->>W: updateResolutionBadge()   // 首次拿到 width/height 时刷新 "1080P"
        W->>VS: (内部 renderTick 自绘取帧)
    end
    U->>CB: 点击「上一帧」
    CB->>W: onPrevFrame
    W->>W: if playing → pause(); stepFrame(-1) → onSeekBy(-1/fps)
    W->>C: seek(target)
    W->>VS: seekTo(target)
```

---

## 7. QSS 令牌表（`resources/theme/theme.qss` 的 `@token` 全量）

| 令牌 | 值 | 用途 |
|---|---|---|
| `@bgWindow` | `#1A1A1C` | gutter / 面板外底色 |
| `@bgTitleBar` | `#222224` | 标题栏 |
| `@bgSidePanel` | `#28282A` | 侧栏卡片 |
| `@bgControlBar` | `#242426` | 控制栏 |
| `@bgVideo` | `#0E0E0E` | 视频区 |
| `@bgItem` | `#1F1F21` | 列表条目底 |
| `@bgItemActive` | `#CFCFD1` | 当前播放条目底 |
| `@textItem` | `#E8E8EA` | 条目文字 |
| `@textItemActive` | `#1F1F21` | 当前条目文字 |
| `@textPrimary` | `#E8E8EA` | 标题栏文字 / 中央按钮 |
| `@textSecondary` | `#9A9A9C` | 时间 / 面板标题 |
| `@textMuted` | `#7A7A7C` | 徽标文字 |
| `@border` | `#2B2C2F` | 窗口 1px 边框 |
| `@divider` | `#2D2D2D` | 控制栏顶部分隔线 |
| `@trackIdle` | `#3A3A3C` | 进度/音量未填充 |
| `@trackPlayed` | `#F2F3F5` | 进度已填充 |
| `@handle` | `#FFFFFF` | 进度滑块 |
| `@iconIdle` | `#C9C9CB` | 控制栏图标常态 |
| `@iconHover` | `#FFFFFF` | 图标 hover |
| `@btnPill` | `#3A3A3C` | 播放圆底 / 1080P 徽标底 / pill 按钮 |
| `@btnPillHover` | `#4A4A4C` | pill hover |
| `@closeHover` | `#E8112D` | 关闭按钮 hover 底 |
| `@openBtnBg` | `rgba(58,58,60,0.85)` | 中央打开按钮 |
| `@badgeBg` | `#3A3A3C` | 分辨率徽标 |
| `@rWindow` | `16px` | 窗口圆角 |
| `@rPanel` | `10px` | 侧栏卡片圆角 |
| `@rItem` | `8px` | 条目圆角 |
| `@fsTitle` | `15px` | 标题栏字号 |
| `@fsBody` | `13px` | 条目/正文 |
| `@fsSmall` | `11px` | 时间/徽标 |
| `@fontUi` | 运行时探测 | 字体族 |

---

## 8. 任务分解（5 个任务，按依赖顺序，可直接派工）

> 规则：T01 必须是基础设施（配置 + 入口 + 依赖声明一个任务）；其余按模块分组，每个任务 ≥3 个文件；除 T05 外都只依赖 T01，避免长链。

### T01 基础设施 · 主题 · 品牌资产（P0）
- **源文件**：`CMakeLists.txt`（AUTORCC + qrc + 新增源 + `XC_BUILD_ICON_TOOL`）、`resources/resources.qrc`、`resources/theme/theme.qss`、`include/xinchuang/ui/Theme.hpp`、`src/ui/Theme.cpp`、`include/xinchuang/brand/LogoArt.hpp`、`src/brand/LogoArt.cpp`、`resources/brand/hqvplayer.svg`、`tools/gen-icons.sh` + `tools/gen-icons/main.cpp`、`resources/icons/app/*.png`、`src/app/main.cpp`
- **依赖**：无
- **要点**
  1. `CMAKE_AUTORCC ON`；qrc 只挂到 `hqvplayer` 可执行目标（不要挂静态库，避免资源初始化顺序坑）；无 Qt 的降级构建必须仍然通过。
  2. `Theme::install()` 支持三处兜底取 qss（qrc → `$XC_THEME_PATH` → 源码树相对路径），保证 `hqvplayer-dnd-probe` 这种直接 new MainWindow 的探针不崩。
  3. `Theme::styleSheet()` 必须是纯函数（可单元断言：无残留 `@`、必须含 `#28282A`）。
  4. `LogoArt` 严格按 §2.3 数值；**H 用 path 不用字体**；跑 `tools/gen-icons.sh` 生成 8 个尺寸 PNG 并提交。
  5. `main.cpp` 只加三行（install / setWindowIcon / setOrganizationName），不动任何装配逻辑。
- **完成判据**：`cmake -DXC_DISABLE_QT5=ON` 降级构建通过；`kylin-build.sh` 全量构建通过；`theme.qss` 里没有裸色值（全部 `@token`）；PNG 8 张齐备且 256 尺寸下环缺口/银尾可见。

### T02 无边框窗口骨架（P0）
- **源文件**：`include/xinchuang/ui/FramelessWindow.hpp`、`src/ui/FramelessWindow.cpp`、`include/xinchuang/ui/TitleBar.hpp`、`src/ui/TitleBar.cpp`、`src/ui/MainWindow.cpp`（仅窗口 flags/标题栏装配部分）、`include/xinchuang/ui/MainWindow.hpp`（成员）
- **依赖**：T01
- **要点**
  1. `applyShape()`：圆角 `QPainterPath` → `toFillPolygon` → `QRegion` → `setMask`；最大化时清空 mask。
  2. alpha visual 探测 → Plan A/B 切换（§3.2）；`XC_UI_TRANSLUCENT` 可强制。
  3. 拖动/8 向缩放/双击最大化/最小化/关闭**全部走 `qApp` eventFilter**，白名单规则见 §3.3；`XC_UI_RESIZE_BAND` 可调。
  4. `maximize` 的 WM 拒绝兜底（`availableGeometry` + `m_fakeMaximized`）。
  5. `TitleBar` 自绘：标题左内边距 24、字号 15、3 个 44×44 按钮、hover 底色 `#333335`、关闭 hover `#E8112D`；图标走 `IconFactory`（T03 提供，本任务可先用占位 QPainter 直线，T03 合并后替换——**接口按 §5.1 signature 先定死**）。
  6. `FramelessWindow` 必须 `setAttribute(WA_StyledBackground,true)` 之外还要**自己 paintEvent 画 1px 边框**（QSS 在顶层窗口上画边框会被 centralWidget 盖住）。
- **完成判据**：见 §9 的 B1–B9 全绿；缩放 8 个方向都能拉动且最小尺寸 640×400 生效；最大化后无 16px 圆角残留、mask 已清空（`mask().isEmpty()`）。

### T03 控制条重写 + 图标体系（P0）
- **源文件**：`include/xinchuang/ui/IconFactory.hpp`、`src/ui/IconFactory.cpp`、`include/xinchuang/ui/PlayerControlBar.hpp`、`src/ui/PlayerControlBar.cpp`、`include/xinchuang/ui/SeekSlider.hpp`、`src/ui/SeekSlider.cpp`、`src/ui/MainWindow.cpp`（`wireControlBar` 段）
- **依赖**：T01
- **要点**
  1. 22 个 glyph 的 path 定义（附录 A 给的几何），`24×24` 网格、stroke 圆头、`QPainter::Antialiasing`。
  2. `QIcon` 三态着色 + `QHash` 缓存（key 含 dpr）。
  3. 布局严格按 §0/D 与 §2.1：上行 `[00:00][SeekSlider stretch][00:00]`，下行左组 `⏮| ▶ |⏭ ◀◀ ▶▶`，右组 `🔊 + 音量 [1.0x][1080P][全屏][列表][画中画][⋯]`。
  4. `SeekSlider`：`mousePressEvent` 直接定位（`QStyle::sliderValueFromPosition`），拖拽时 `sliderDown` 期间不回写值（防抖）；`updatePosition` 期间若用户正在拖 → 不加锁只跳过。
  5. 倍速用 `QMenu` 而非 `QComboBox`（5.9 的 combo 弹层白边已踩过）；「⋯」菜单向上弹。
  6. 所有按钮 `setProperty("xcNoDrag", true)`（配合 T02 白名单）。
  7. 全部图标/样式走 `IconFactory` + `Theme`，**不允许**再出现 Unicode 字符按钮。
- **完成判据**：`grep -n "◀\|▶\|⛶\|☰\|▣\|▤" src/ui/` 无结果；控制栏在 1180 宽下不换行、不裁切；三态 hover 变色可见；「⋯」菜单三项功能均可用。

### T04 侧栏 + 视频舞台叠层（P1）
- **源文件**：`include/xinchuang/ui/SidePanel.hpp`、`src/ui/SidePanel.cpp`、`include/xinchuang/ui/PlaylistItemDelegate.hpp`、`src/ui/PlaylistItemDelegate.cpp`、`include/xinchuang/ui/PlaylistWidget.hpp`、`src/ui/PlaylistWidget.cpp`、`include/xinchuang/ui/VideoSurface.hpp`、`src/ui/VideoSurface.cpp`、`src/ui/LyricsWidget.cpp`、`src/ui/DirectoryBrowserWidget.cpp`
- **依赖**：T01
- **要点**
  1. `SidePanel` 圆角卡片（`WA_StyledBackground` + `border-radius:10px`），外边距 0/8/8/8，头部「播放列表」+ 浏览切换 + 「+ 添加文件」pill。
  2. `PlaylistItemDelegate`：44 高、圆角 8、左内边距 14、图标 18、单行 `Qt::ElideMiddle`；当前播放项 `#CFCFD1`/深字，其它 `#1F1F21`/`#E8E8EA`，hover 提亮到 `#2A2A2C`。
  3. `PlaylistWidget`：保留全部拖放/去重/回调行为，只加 `setPlayingPath/selectNext/selectPrev` 与 delegate 装配；**objectName 必须保持 `playlistWidget`**。
  4. `VideoSurface`：`showToast(text,ms)` 画在视频区左下（圆角药丸 `rgba(20,20,22,0.86)` + `#E8E8EA` 文字 12px），`WA_OpaquePaintEvent`，背景 `#0E0E0E`（无媒体时）。
  5. 删除 `StatusBar`，`DirectoryBrowserWidget`/`LyricsWidget` 仅换色。
- **完成判据**：列表三项外观与 §2.1/§2.2 一致；播放中当前项高亮跟随切换（用 `selectNext` 验证）；toast 4s 自动消失且不遮进度条；播放列表拖放回归通过（dnd_probe）。

### T05 集成 · 行为联调 · 打包交付（P0）
- **源文件**：`src/ui/MainWindow.cpp`、`include/xinchuang/ui/MainWindow.hpp`、`src/app/MimeRegistrar.cpp`、`tools/kylin-package.sh`、`CMakeLists.txt`（`project(... VERSION 0.6.0)`）、`README.md`（版本与 UI 说明）、`tools/ui-verify-0.6.0.sh`、`tests/qt/dnd_probe.cpp`、`docs/qa/QA-REPORT-KYLIN-UI-V0.6.0.md`
- **依赖**：T02、T03、T04
- **要点**
  1. 整体装配（§3.7 结构）+ 回调全接线：上一帧/下一帧（`stepFrame`）、上一个/下一个条目、音量/静音、倍速、全屏、列表、画中画（迷你模式）、分辨率徽标、停止/截图/批量。
  2. `updateCenterOpenButton()` 单点收口显隐规则（§3.4）。
  3. 全屏联动：隐藏 `TitleBar`/`SidePanel`，圆角置 0 + 清 mask，控制条 auto-hide 逻辑沿用 0.5.2 的 timer（**不要**改成 overlay）。
  4. 迷你模式进出要恢复 `maximized/normal` 状态与圆角。
  5. 打包：`PKG_VERSION=0.6.0`、`PKG_ROOT` 同步、新 logo SVG + PNG 序列安装、`Comment` 更新；`MimeRegistrar` 图标路径优先级改 PNG。
  6. `hqvplayer-dnd-probe` 与 `xc_core` 测试全绿（黑名单目录 sha256 基线 80 项 **不得变动**）。
  7. 验收脚本落地（§9 自动化部分）。
- **完成判据**：`baseline.sha256` 校验全通过；deb 里 `usr/share/icons/hicolor/{scalable,16x16..256x256}/apps/hqvplayer.*` 齐备；§9 全部 A/B/C 组通过。

```mermaid
graph TD
    T01[T01 基础设施·主题·品牌资产] --> T02[T02 无边框窗口骨架]
    T01 --> T03[T03 控制条重写 + 图标体系]
    T01 --> T04[T04 侧栏 + 视频舞台叠层]
    T02 --> T05[T05 集成·联调·打包]
    T03 --> T05
    T04 --> T05
```

**共享约定（Shared Knowledge）**

```
1. 所有颜色/圆角/字号只能来自 Theme 令牌，禁止在控件里写字面量色值。
2. 图标只能来自 IconFactory，禁止 Unicode 拼图；禁止引入 QtSvg / SVG 资源。
3. 任何跨线程回调（PlaybackCallbacks）只写入 MainWindow 的互斥信箱，UI 线程定时器消费（0.5.2 既有约定不变）。
4. 窗口圆角/边框只由 FramelessWindow 负责；子控件不得自己画窗口外缘。
5. objectName 契约：videoSurface / playlistWidget / centerOpenButton / controlBar 保持，供 dnd_probe 定位。
6. 按钮类控件统一 setProperty("xcNoDrag", true)。
7. 黑名单目录（src/core、src/probe、src/repair）零改动；不新增第三方依赖；不动 RUNPATH；XC_ENABLE_GPL 保持 OFF。
8. Qt 5.9 QSS 子集：禁用 box-shadow/transform/filter/backdrop-filter/::before/::after/CSS 变量。
```

---

## 9. 验收标准（可量化）

### A. 像素 / 色值（1180×680 窗口，DPR=1，截图后 `convert <shot> -crop 1x1+X+Y ...`）

| # | 断言 | 期望 |
|---|---|---|
| A1 | 标题栏底色 (600,20) | `#222224` ±2 |
| A2 | 视频区底色 (400,400) | `#0E0E0E` ±1 |
| A3 | 侧栏卡片底色 (1000,500) | `#28282A` ±2 |
| A4 | 控制栏底色 (400,640) | `#242426` ±2 |
| A5 | 当前播放条目底 (900,150) | `#CFCFD1` ±3 |
| A6 | 非当前条目底 (900,200) | `#1F1F21` ±2 |
| A7 | gutter（视频与侧栏之间，x≈865,y=400） | `#1A1A1C` ±2 |
| A8 | 窗口四角半径外的像素 (1,1)/(1178,1)/(1,678)/(1178,678) | **不是窗口内的深色**（mask 生效：该点为父窗口外/桌面） |
| A9 | 窗口 1px 边框 (x=0,y=340) 或 (x=1179,y=340) | `#2B2C2F` ±6 |
| A10 | 播放按钮圆直径 | 44 ±2 px，圆心距控制栏底 2×? 见 §2.1 行高 56 |
| A11 | 进度条已播段 (seek 到 50%) 色 | `#F2F3F5` ±6 |
| A12 | 右侧「1080P」徽标高度 | 24 ±1 px，圆角可见 |

### B. 行为（逐项手测，缺一不可）

| # | 项 | 判据 |
|---|---|---|
| B1 | 拖动标题栏 | 窗口跟手，无抖动、无累计偏移（拖 500px 后松手位置偏差 ≤2px） |
| B2 | 双击标题栏 | 最大化 ↔ 还原各一次，圆角随之切换（最大化时 `mask().isEmpty()==true`） |
| B3 | 8 向缩放 | 4 边 + 4 角全部可拉；拉到 640×400 停止；松手后圆角正确 |
| B4 | 边缘光标 | 进入边缘 6px 变 `SizeHorCursor/SizeVerCursor/SizeFDiagCursor/SizeBDiagCursor`，离开恢复箭头 |
| B5 | 最小化/关闭 | 最小化进任务栏；关闭走完整清理（日志无 `Timers cannot be stopped`） |
| B6 | 按钮不拖窗 | 按在播放/进度条/音量/标题栏三键上拖动，窗口**不动**、控件正常响应 |
| B7 | 中央按钮显隐 | 无媒体→显示；播放中→隐藏；暂停→显示；拖入文件悬停→隐藏，离开→按状态恢复；全屏→隐藏 |
| B8 | 5 个播放键 | 上一帧/下一帧每次位移 = 1/fps（1080p25 时 ≈0.04s，位置显示不回退可容忍 1 帧）；上一个/下一个切条目且正在播的话继续播 |
| B9 | 「⋯」菜单 | 停止/截图/批量三项与 0.5.2 行为一致（截图文件真的落盘） |
| B10 | 音量 | 滑块改音量、点图标静音/取消静音，图标随之切换 |
| B11 | 倍速 | 六个档位可选，label 同步 `1.0x/1.25x/1.5x/2x/4x/8x/16x` |
| B12 | 分辨率徽标 | 有视频→`${height}P`；纯音频→`音频`；无媒体→`--` |
| B13 | 画中画 | 进入 360×202 置顶迷你窗（隐藏标题栏/侧栏/控制条，悬停显示控制条）；退出恢复原尺寸与状态 |
| B14 | 全屏 | 标题栏/侧栏隐藏，控制条 2.6s 自动隐藏，鼠标贴底边唤出；退出恢复 |
| B15 | 拖放回归 | 视频/音频/目录/多文件拖到画面区、控制栏、侧栏、列表 → 均入列并起播（dnd_probe + 手测） |
| B16 | 歌词层 | .lrc 仍显示在视频区下方且不遮进度 |
| B17 | 高 DPI | `QT_SCALE_FACTOR=1.5` 下图标不糊、布局不重叠 |
| B18 | 无合成器降级 | `XC_UI_TRANSLUCENT=0` 下四角仍圆、无黑角（mask 生效） |

### C. 工程

| # | 断言 |
|---|---|
| C1 | `tools/kylin-build.sh` 全量构建 0 error；`-DXC_DISABLE_QT5=ON` 降级构建 0 error |
| C2 | `tools/compat227-build.sh`（Qt 5.9.5 + glibc 2.27）构建通过 |
| C3 | `baseline.sha256` 80 项校验全通过（core/probe/repair 零改动） |
| C4 | `hqvplayer-dnd-probe` 与 `tools/run_all_tests.sh` 全绿 |
| C5 | `grep -rn "QtSvg\|QSvgRenderer\|setStyleSheet" src/ui/` 只允许 Theme.cpp 一处 setStyleSheet |
| C6 | `grep -rn "◀\|▶\|⛶\|☰\|▣\|▤" src/ui/` 无结果 |
| C7 | `strings build/.../hqvplayer | grep -i "libQt5Svg"` 为空（确认没混入新依赖） |
| C8 | deb 内含 8 个尺寸 PNG + scalable SVG；`/opt/hqvplayer` 之外无新增路径 |

---

## 10. 风险与待明确事项

### 10.1 风险（按严重度排序）

| # | 风险 | 影响 | 缓解 |
|---|---|---|---|
| R1 | **mask 圆角的 1px 锯齿**在浅色壁纸上可见 | 观感 | 圆角 16 已足够；若不可接受，开 `XC_UI_TRANSLUCENT=1` 走 Plan B（要求有合成器）。验收时两种模式都截图对比 |
| R2 | ukui 原生子窗口导致「按在控制栏上拉不动窗口底边」 | 可用性 | 全部缩放判定挂在 `qApp` eventFilter（D5）；B3 作为回归门禁 |
| R3 | `WA_TranslucentBackground` 在 kare 容器里可能拿到 ARGB 却**不合成**（黑窗） | 严重（全黑） | 默认不启用透明；仅 `XC_UI_TRANSLUCENT=1` 显式开启，且 show 后仍检查 `alphaBufferSize` |
| R4 | 60fps 视频 + 整窗重绘性能 | 卡顿 | `WA_OpaquePaintEvent`；控制栏/侧栏不参与每帧重绘（避免 `update()` 冒泡到父窗）；性能按 0.5.2 的帧率基线对比 |
| R5 | 逐帧步进语义（D10）与用户预期不一致 | 体验 | 暂停 + 精确 seek；文案 tooltip「前进一帧（按帧率换算，≈40ms）」；B8 明确容忍度 |
| R6 | 画中画被理解为「第二窗口」 | 需求偏差 | 已与需求方确认口径：迷你置顶窗；文档 §3/`Comment` 里统一叫「迷你窗口（画中画）」 |
| R7 | 字体缺失导致中文/字号跳变 | 观感 | `Theme` 探测 `Noto Sans CJK SC → WenQuanYi Micro Hei → DejaVu Sans`；标题文字宽度验收用「≤120px」而非绝对像素 |
| R8 | `QMenu` 在 5.9 下的原生白边 | 观感 | 与 0.5.2 的 `QComboBox` 同类问题；`QMenu{background;border}` + `QMenu::item:selected` 双写，加 `setWindowFlags(Qt::Popup|Qt::FramelessWindowHint)` 兜底 |
| R9 | 新增 `resources/` 后 `AUTORCC` 在降级构建（无 Qt）下报错 | 构建 | qrc 只在 `if(Qt5_FOUND AND MPV_FOUND)` 分支内 add 到可执行目标；降级分支不引用 |
| R10 | 侧栏头部新增「浏览」切换按钮偏离设计稿 | 观感 | 20×20 次级灰图标，视觉权重最低；若不接受，可退化为「⋯」菜单里的「打开文件夹」入口（功能仍保留） |

### 10.2 待明确（我已给出默认决策，若要改请回到架构层）

1. **是否保留外发光/柔和阴影**：默认不做（§3.2）。若必须，需确认目标机有合成器，否则会出现灰边。
2. **侧栏是否必须保持 25% 固定**：默认 300px @1180（=25.4%）且可拖拽，记忆到 `QSettings`（`ui/sidePanelWidth`）。
3. **关闭按钮 hover 红色**（`#E8112D`）在稿上是白色线性 X → 默认按平台惯例给红底。
4. **「1080P」是否要可点**：默认只读展示 + 点击弹 toast 显示 `1920×1080 @ 25fps`。
5. **音量滑块宽度**：稿内约 90px（@1920）→ 62 @1180；若嫌窄可给 72。
6. **播放列表面板是否显示「文件 01/02/03」示例名**：实际显示真实文件名（截断），稿内示例名不入代码。
7. **状态提示的落位**：默认视频区左下角 toast；若希望消息永驻，可加 `XC_UI_LOG_STATUS=1` 同时写 stderr（已有 stderr 日志）。

---

## 附录 A · 22 个图标几何（24×24 网格，stroke-width 2，圆头端点）

| Glyph | 描述（坐标以 24×24 计） |
|---|---|
| `PrevFrame` | 竖线 x=5 从 y=6→18（宽 2）+ 三角 (19,6)-(9,12)-(19,18) 实心 |
| `NextFrame` | 镜像：竖线 x=19 + 三角 (5,6)-(15,12)-(5,18) |
| `Play` | 三角 (8,5)-(8,19)-(19,12) 实心 |
| `Pause` | 两个 3×14 圆角矩形 x=8/x=14, y=5 |
| `PrevItem` | 两个三角：(12,6)-(4,12)-(12,18) + (21,6)-(13,12)-(21,18) |
| `NextItem` | 镜像 |
| `VolumeHigh` | 喇叭 path（x 3..10，y 9..15）+ 两条弧（r=5/8） |
| `VolumeLow` | 喇叭 + 一条弧 |
| `VolumeMute` | 喇叭 + 斜线 (14,9)→(20,15)、(20,9)→(14,15) |
| `FullscreenEnter` | 四角 L 形（左上 (4,9)-(4,4)-(9,4)，其余镜像） |
| `FullscreenExit` | 四角 L 形反向（向内） |
| `Playlist` | 三条横线 x 9→20，y=7/12/17（宽 2）+ 左侧三个 2×2 圆点 |
| `Pip` | 外框 18×14 圆角 2 + 内框 8×6 位于右下 |
| `More` | 三个 r=1.6 圆点 (6,12)/(12,12)/(18,12) |
| `Folder` | 文件夹 path（顶盖 + 主体，圆角 2） |
| `AddFile` | 「+」：两条 2×10 交叉 + 可选文件底 |
| `FileEntry` | 纸张 path（右上角折角）+ 两条内容线 |
| `ChevronDown` | (8,10)-(12,14)-(16,10) 折线 |
| `WinMinimize` | hline y=12，x 5→19（宽 1.4） |
| `WinMaximize` | 方框 10×10 描边 1.4，x/y 7..17 |
| `WinRestore` | 两个错位方框（前 9×9，后 9×9 偏移 3） |
| `WinClose` | 两条对角线 (6,6)-(18,18)、(18,6)-(6,18)，宽 1.4 |

---

## 附录 B · 与设计稿的已知偏差（需产品确认）

| # | 偏差 | 原因 | 影响面 |
|---|---|---|---|
| 1 | 无外发光阴影（默认） | 无合成器时假阴影变灰边 | 视觉 |
| 2 | 圆角边缘 1px 硬边 | mask 无抗锯齿 | 视觉（可开 Plan B 改善） |
| 3 | 侧栏头部多一个「浏览」图标按钮 | 保住 0.5.x 的文件浏览功能 | 视觉（+20px 一个次级图标） |
| 4 | 全屏时控制条为底部条带而非覆盖视频 | 避免 reparent 导致原生句柄重建 | 交互观感 |
| 5 | 关闭按钮 hover 为红底 | 桌面平台惯例 | 交互 |
| 6 | 列表条目文字用真实文件名 | 设计稿是示例占位 | 内容 |
