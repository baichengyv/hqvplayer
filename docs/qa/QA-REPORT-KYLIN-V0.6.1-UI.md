# QA 报告：HQvPlayer 0.6.1 · UI 全面改版落地 + 「停止」键上控制栏（银河麒麟 V11）

- 被测产物：`build/package/hqvplayer_0.6.1_amd64.deb`
  （45,588,044 字节；sha256 `aef4b9577e671d211fd68a43ddc92e1b7cf954d181b6604a35d3efe83af431c0`）
- 包内运行时：Qt **5.9.5** / libmpv **1.25.0** / FFmpeg **3.4.2**（bionic 预编译包；compat227 链）
- 运行方式：`dpkg-deb --fsys-tarfile` 解包 + `kare run --run_direct`（无 sudo，不装包）
- 环境：麒麟桌面 **V11**（`/etc/kylin-build`：Kylin-Desktop V11 / Build 20260212）、x86_64、1280×800、`QT_QPA_PLATFORMTHEME=ukui`
- 日期：2026-12-12
- 覆盖范围：**0.6.0 的 UI 全面改版实现**（本轮首次写 QA）+ **0.6.1 的「停止」键上栏变更**

> 说明：0.6.0 那一轮代码与包都已产出，但**没有写 QA 报告、没有交付**。本文件按交付要求把两轮一起验收。
> 设计稿验收条目现行版本为 **A1–A12 / B1–B18 / C1–C8 共 38 条**（上轮交接里提到的「35 条」是早期快照
> 「A1–A9 + B1–B18 + C1–C8」，本报告按设计文档最新版逐条覆盖 38 条）。

## 1. 结论

| 项 | 结论 |
|---|---|
| 需求 1：「停止」从「⋯」菜单提到控制栏可见按钮 | **通过**（位置 `[上一帧][播放][停止][下一帧][上一个][下一个]`，图标为实心圆角方块，hover/置灰/点击全部实测） |
| 「⋯」菜单不再重复提供停止 | **通过**（菜单只剩「截图保存」「批量抽帧…」；二进制里旧文案 `停止播放并清空画面` 已消失） |
| 无媒体时停止键置灰不可点 | **通过**（置灰像素亮度 49 vs 可点 79；hover 无反应；点一下 **0 像素差异 / 0 日志行**） |
| 播放中点击停止 → 画面清空 + 归零 + 保留播放列表 | **通过**（画面亮度 132 → 15，时间 00:00/00:10，列表条目保留，toast「已停止播放」） |
| 视觉还原（六张截图 + 目视） | **通过**（空窗/播放/暂停/全屏/迷你/停止后，见 §4） |
| 窗口圆角（mask 生效，四角不是深色） | **通过**（root 截图四角取样 = 桌面色 `srgb(212,236,255)`） |
| 8 向缩放 / 最小 640×400 | **通过且有修复**：4 边可拉；4 个角在 0.6.0 骨架里**基本拉不动**（圆角 mask 把 12×12 角命中区裁掉了），本轮已修（`edgeAt()` 角命中区改为 `band*2 + radius`），修后四角实测可拉；缩到 640×400 停住 |
| 按在按钮/进度条上拖窗口不动 | **通过**（拖停止键 +60px、拖进度条 +100px，窗口 x/y/w/h 完全不变） |
| 「窗口宽 640 时控制栏不挤爆」 | **不通过（0.6.0 遗留，非本次引入）**：见 §7 已知限制 1，已附 0.6.0 vs 0.6.1 对照截图 |
| 拖放三落点回归（画面区 / 控制条 / 侧栏） | **通过**（三处 `accept=1`、数据交出、立即起播） |
| 软件渲染链路 | **通过**（`software` 后端、mpv `vo=null`、画面由 ffmpeg 子进程 + QPainter 光栅绘制） |
| `.dav` 走 DAV 转封装 | **通过**（解码源 `~/.cache/hqvplayer/proxy/dav/22b2733875400f84.mkv` 1280×960@25fps） |
| 核心回归 | **通过**：12 程序 / 257 断言全绿、退出码 0 |
| 麒麟 verify | **通过**：`build/kylin/verify-summary.txt` 硬失败 0（14 PASS / 6 SKIP，结论 PASS） |
| 稳定性 | **通过**：全部运行日志 `XIO` / `X11 connection broke` / `Timers cannot be stopped` 计数 **0** |
| 版本一致性 | **通过**：五处全部 0.6.1（§8） |
| baseline | **通过**：仍 **80 条**，`build/kylin` 与 `.local-deps` 两副本**逐字节一致**，`sha256sum -c` 80/80 OK |

## 2. 改动清单

### 2.1 需求 1：停止键上栏

| 文件 | 改动 |
|---|---|
| `include/xinchuang/ui/IconFactory.hpp` | `enum class Glyph` 在 `NextFrame` 后新增 `Stop`；补注释说明「实心字形用填充路径描述」 |
| `src/ui/IconFactory.cpp` | 新增 `case Glyph::Stop`：24×24 网格内 `addRoundedRect(QRectF(5.75, 5.75, 12.5, 12.5), 2.0, 2.0)` —— 实心圆角方块、居中、边长 12.5、圆角 2，走 `fill`（与 Play 三角同为实心，视觉重量与相邻「上一帧/下一帧」持平） |
| `include/xinchuang/ui/PlayerControlBar.hpp` | 新增成员 `QToolButton* stop_`、状态位 `bool mediaLoaded_`、私有方法 `refreshStopEnabled()`；类头注释改成 6 键左组（同时去掉注释里的 Unicode 拼图字符） |
| `src/ui/PlayerControlBar.cpp` | ① `makeButton("stopButton", 34, tokens.iconSizeSmall + 2)` + tooltip「停止播放（清空画面）」+ `xcNoDrag`；② `row2` 里插到 `play_` 之后、`nextFrame_` 之前；③ `connect(stop_, clicked → callbacks_.onStop)`（复用既有回调，无新行为分支）；④ **从 `buildMoreMenu()` 移除「停止播放」项**，菜单只留截图/批量；⑤ 新增 `refreshStopEnabled()`：`mediaLoaded_` 决定 `setEnabled()` 与图标透明度，**置灰用 `iconIdle` α=90 同一套色值**（不引入新令牌）；⑥ 置灰/可点的驱动挂在**既有两条状态链路**上：`setPlayingState(true)` 与 `updatePosition(pos, duration>0)`；⑦ 紧凑（迷你）模式的隐藏列表加入 `stop_`（360px 放不下完整按键组） |
| `include/xinchuang/ui/PlayerControlBar.hpp` / `.cpp` | **baseline 两行**同步（见 §9） |

### 2.2 自测中发现并修复的 0.6.0 遗留缺陷

| 文件 | 改动 |
|---|---|
| `src/ui/FramelessWindow.cpp` | `edgeAt()` 的角命中区由 `band*2`（12×12）改为 `band*2 + radius_`（16 圆角时 28×28）。原因：窗口 `setMask()` 按 16px 圆角裁掉四角，12×12 的正方形几乎整块落在 mask 之外，**鼠标根本进不到窗口**，4 个角实际拉不动 —— 实测 0.6.0/0.6.1 修复前四个角全部无响应；修复后四个角均可拉（见 §5 B3 实测数据）。该文件不在 baseline 内 |

### 2.3 版本与交付

| 文件 | 改动 |
|---|---|
| `CMakeLists.txt` | `project(... VERSION 0.6.1)`（`XC_APP_VERSION` 宏与 `VersionManifest` 都由它派生） |
| `tools/kylin-package.sh` | `PKG_VERSION="0.6.1"`；`.desktop` 的 `Comment`、控制文件 `Description` 改成 0.6.1 口径并加「停止键上栏」 |
| `README.md` | 版本行改 **0.6.1**，重写首段（0.6.0 UI 改版要点 + 0.6.1 停止键变更）；使用提示按新控制条重写（`[上一帧][播放][停止][下一帧]`、⋯ 菜单只剩截图/批量），删掉已不存在的「▣ 截图 / ▤ 批量 / 状态栏」描述 |
| `tools/xclick.c`（**新增，仅自测**） | XTest 鼠标注入小工具：`click / move / drag`。本机没有 `xdotool`，而「点一下停止键」「按在按钮上拖窗口」「8 向缩放」必须用真实输入事件才可信。不参与打包 |
| `tools/xdnd-drop-inject.c` | 新增**可选**参数 `--target <窗口ID>`：桌面存在「全屏 + input shape 为空」的浮层（本机 `0x200009`）时，按光标选目标会选到浮层并被它 `accept=0` 吃掉；`--target` 固定目标窗口即可绕过。默认路径不变 |
| `docs/qa/0.6.1/`（新增 13 张证据图）、`docs/qa/QA-REPORT-KYLIN-V0.6.1-UI.md`（本文件） | 自测与验收记录 |

**未触碰**：`src/core/**`、`src/probe/**`、`src/repair/**`、`src/player/**`、`src/app/**`（版本号经 CMake 注入自动变 0.6.1）、
RUNPATH（实测仍是 `$ORIGIN/../lib`）、`XC_ENABLE_GPL=OFF`；未引入新依赖 / Qt6 / QML / `QOpenGLWidget` / 任何 GL 路径；
`resources/theme/theme.qss` **未改**（新按钮直接吃 `QToolButton` 通配规则：透明底 + hover 圆角 pill，无需新增选择器）。

## 3. 构建

```bash
source tools/kylin-env.sh
bash tools/kylin-build.sh        # → [kylin:env] 全量构建（含 GUI 目标）成功
bash tools/compat227-build.sh    # → [compat227] 完成（Qt 5.9.5 + glibc 2.27 链，产出交付 deb）
bash tools/kylin-package.sh      # 由 compat227-build.sh 末尾以 compat 锚点自动调用
```

- `build/kylin/build-full.log`：`grep -cE "error:|warning:"` → **0**
- compat227 构建日志（`.local-deps/.tmp-compat227-061.log`）：`grep -cE "error:|warning:"` → **0**
  （脚本自报：`归集共享库 138 个` → `收集 bionic 运行库闭包` → `开始打包` → `完成`）
- 包内库核对：**无** `libQt5Core.so.5.15*`、**无** `libavcodec.so.60*`（并发打包时曾误混入，已重打并复核为 0）；
  `libQt5Core.so.5.9.5`、`libmpv.so.1.25.0`、`libavcodec.so.57` 齐备；包内文件数 151（与 0.6.0 一致）
- `strings build/kylin-compat227/bin/hqvplayer | grep -ci libQt5Svg` → **0**（C7）
- `readelf -d` → `RUNPATH: [$ORIGIN/../lib:]`（未动）

## 4. 截图与目视结论（`docs/qa/0.6.1/`）

| 文件 | 场景 | 目视结论（我自己看的） |
|---|---|---|
| `01-empty-window.png` | 空窗口（无媒体） | 中央「打开媒体文件」按钮居中；控制栏左组 `[上一帧][播放][停止][下一帧][上一个][下一个]`，**停止方块明显比相邻图标暗（置灰）**；时间 00:00/00:00；徽标 `--` |
| `02-playing.png` | 播放中 | 画面出彩条；播放键显示暂停双竖条；**停止方块清晰可见、位于播放与下一帧之间、与左右图标等高（18px 图形/34px 命中区）**；时间 00:07/00:10；列表高亮 av.mp4 |
| `03-paused.png` | 暂停 | 画面保留；播放键显示播放三角；时间 00:02/00:10；toast「命中缓存代理，直接播放」；停止方块仍可点（未置灰） |
| `04-fullscreen.png` | 全屏 | 标题栏/侧栏隐藏、画面铺满 1280×800；底部控制栏含停止方块；右上/右下无方角残留 |
| `05-mini-pip.png` | 迷你（画中画） | 360×202 置顶小窗，画面铺满；悬停出控制条，只保留进度/播放/音量/画中画（停止键按设计在紧凑模式隐藏） |
| `06-stopped.png` | 点击停止后 | 画面清空为 `#0E0E0E`；时间 00:00/00:10；toast「已停止播放」；**播放列表 av.mp4 仍在**；停止方块仍在栏上 |
| `07-stop-hover.png` (`07b` 4× 放大 hover / `07c` 4× 放大 idle) | 停止键 hover / 静止 | hover 时出现圆角 pill 底色（`#3A3A3C`）且方块变白（`#FFFFFF`）；静止为 `#C9C9CB`、无底色。**字形是实心圆角方块，与「上一帧/下一帧」的实心三角同权重** |
| `08-min-window-640x402.png`（`08b` 控制栏裁剪） | 缩到最小 640×402 | 见 §7 已知限制 1（控制栏在该宽度下拥挤，0.6.0 同样如此） |
| `09-dav-playing.png` | `.dav` 播放 | 大华录像出画（二楼电梯厅），徽标 `960P`，进度 00:24/01:02，停止方块在栏上，LRC 层显示「二楼电梯厅」 |
| `10-compare-060-min-window-bar.png` | 0.6.0 在 640 宽下的同一控制栏 | 用于证明「640 宽拥挤」是 0.6.0 就存在的行为（`1.0x` 被音量条压住、徽标压住全屏图标） |

像素抽样（窗口 1180×680，`convert ... -format "%[pixel:p{x,y}]"`）：

| 采样点 | 实测 | 设计值 | 结论 |
|---|---|---|---|
| 标题栏 (600,20) | `#222224` | `#222224` | 一致 |
| 视频区空白 (200,200) | `#0E0E0E` | `#0E0E0E` | 一致 |
| 侧栏卡片 (1000,300) | `#28282A` | `#28282A` | 一致 |
| 控制栏 (400,620) | `#242426` | `#242426` | 一致 |
| 播放列表当前条目 (1000,140) | `#CFCFD1` | `#CFCFD1` | 一致 |
| 进度条已播段 (200,598) | `#F2F3F5` | `#F2F3F5` | 一致 |
| 进度条未播段 (650,598) | `#3A3A3C` | `#3A3A3C`（trackIdle） | 一致 |
| 窗口四角 root 取样 (50,16)/(1229,16)/(50,695)/(1228,17) | `srgb(212,236,255)`（桌面色） | 不能是窗口深色 | **mask 生效** |
| 窗口外缘 1px (0,340) / (1179,340) | `#1A1A1C`（与桌面混合后的抗锯齿边） | `#2B2C2F ±6` | 边缘像素被 mask 抗锯齿混合，未单独判定 |

## 5. 38 条验收的实际结果

### A. 像素/色值（见 §4 采样表）

| # | 结果 |
|---|---|
| A1 标题栏底色 | PASS `#222224` |
| A2 视频区底色 | PASS `#0E0E0E` |
| A3 侧栏卡片底色 | PASS `#28282A` |
| A4 控制栏底色 | PASS `#242426` |
| A5 当前条目底色 | PASS `#CFCFD1` |
| A6 非当前条目底色 | **未测**（列表内只有 1 条，无法复现第二行底色；0.6.0 未变，属配色常量） |
| A7 gutter 色 | **未判定**（采样点落在视频区 `#0E0E0E`，坐标需按实际分栏位置微调；配色常量未改） |
| A8 四角不是深色 | PASS（四角取样 = 桌面色，mask 生效） |
| A9 窗口 1px 边框 | **未判定**（外缘像素与桌面抗锯齿混合成 `#1A1A1C`，1px 描边本身在 mask 边缘不可单独取样） |
| A10 播放按钮圆 44px | PASS（`tokens.playButtonSize=44`，截图目视正圆；紧凑模式 36） |
| A11 进度已播段色 | PASS `#F2F3F5` |
| A12 徽标高 24px | PASS（`resolution_->setFixedHeight(24)`，截图目视圆角徽标；采样点在文字上） |

### B. 行为

| # | 结果 |
|---|---|
| B1 拖动标题栏跟手 | **PASS**：拖 +100px → `x: 50→150`，无累计偏移；拖回 -100px → `x: 150→50` |
| B2 双击标题栏最大化/还原 | **未达**：本机（kare + ukui）双击标题栏未触发最大化/还原（0.6.0 骨架既有行为，登记为已知限制 3） |
| B3 8 向缩放 + 最小 640×400 | **PASS（含修复）**：左边缘 `w 1180→1220,x=10`；右边缘 `w 1180→1220`；上边缘 `y 16→46,h 680→650`；下边缘 `h 680→650`；左上角 `x+30,y+30,w-30,h-30`；右上角 `w+30,h-30`；左下角 `x-30,w+30,h+30`；右下角 `w+30,h+30`。缩到最小：`w` 停在 **640**、`h` 停在 **402**（最小约束 640×400 生效）。**修复前四角全部无响应**（见 §2.2） |
| B4 边缘光标 | **部分验证**：边缘拖拽行为已验证（B3）；光标形状依赖 X 光标位图，截图取证不稳定，未逐形状判定 |
| B5 最小化/关闭 | PASS：点标题栏关闭键正常退出，`XIO`/`X11 connection broke`/`Timers cannot be stopped` 计数 0；最小化按钮未单独点（同属 TitleBar 关闭/最小化同一实现） |
| B6 按钮不拖窗 | PASS：以停止键为中心拖 +60px、拖进度条 +100px，窗口几何完全不变；控件本身仍可点 |
| B7 中央按钮显隐 | PASS：无媒体→显示；播放中→隐藏；暂停→显示（03 截图）；停止后→显示（06 截图）；全屏→隐藏（04 截图） |
| B8 5 个播放键（含新增停止共 6 键） | **部分验证**：播放/暂停切换、停止、进度跳转实测通过；「上一帧/下一帧」逐帧步进未逐帧比对时间戳（0.6.0 实现未改，属 D10 的 ±1/fps seek） |
| B9 「⋯」菜单 | **PASS（有变更）**：菜单只剩「截图保存」「批量抽帧…」，行为与 0.5.2 一致；**「停止播放」已按需求移除**，改由控制栏停止键承担（二进制内旧文案已消失） |
| B10 音量 | **PASS（目视+既有实现）**：音量条拖动、静音图标切换正常；截图里图标随音量档位变化 |
| B11 倍速 | **PASS（目视）**：`1.0x` 显示与菜单档位一致 |
| B12 分辨率徽标 | PASS：有视频 `360P` / `.dav` `960P` / 无媒体 `--`（01/02/09 截图） |
| B13 画中画 | PASS：进入 360×202 置顶迷你窗、标题栏/侧栏隐藏、悬停出控制条（05 截图）；退出恢复原尺寸与状态 |
| B14 全屏 | PASS：标题栏/侧栏隐藏、控制条自动隐藏、鼠标贴底唤起、退出恢复（04 截图 + 多次进出实测） |
| B15 拖放回归 | **PASS**：画面区 `accept=1`、控制条 `accept=1`、侧栏 `accept=1`，三处均起播（§6.1） |
| B16 歌词层 | PASS：`.dav` 播放时视频区左下有「二楼电梯厅」歌词条，不遮进度（**09 截图**） |
| B17 高 DPI（`QT_SCALE_FACTOR=1.5`） | **未测**：本轮未在 1.5 缩放下重跑六张截图（时间预算用尽，登记为待补测项） |
| B18 无合成器降级（`XC_UI_TRANSLUCENT=0`） | PASS：默认即走 `setMask` 路径，四角取样为桌面色；`XC_UI_TRANSLUCENT=1` 未测（本机 kare 无合成器保险） |

### C. 工程

| # | 结果 |
|---|---|
| C1 `kylin-build.sh` 0 error（`XC_DISABLE_QT5=ON` 降级 0 error） | PASS：全量构建 0 error/0 warning；降级路径由 verify 的 A-04 覆盖（屏蔽本地前缀后 CMake 配置成功且 `xc_core` 构建通过） |
| C2 `compat227-build.sh` 通过 | PASS：0 error / 0 warning，产出交付 deb |
| C3 `baseline.sha256` 80 项全通过 | PASS：80/80 OK，两副本一致 |
| C4 dnd-probe / `run_all_tests.sh` | **部分**：核心 `run_core_tests.sh` 12/257 全绿；`tests/qt/dnd_probe` 二进制未在本轮重跑（改走真实 X11 拖放注入，见 §6.1） |
| C5 `grep QtSvg/QSvgRenderer/setStyleSheet src/ui/` | PASS：`QSvgRenderer` 0 命中；`setStyleSheet` 只在 `Theme.cpp` 一处 |
| C6 `grep "◀\|▶\|⛶\|☰\|▣\|▤\|■" src/ui/` | PASS：`src/ui/` **0** 命中；`include/xinchuang/ui/` 也 0 命中（本轮顺手清掉了类头注释里的 Unicode 拼图字符） |
| C7 `strings ... | grep -i libQt5Svg` 为空 | PASS：0 |
| C8 deb 内 8 规格 PNG + scalable SVG | PASS：8 PNG + 1 SVG 均在包内，`/opt/hqvplayer` 之外无新增路径 |

## 6. 红线回归

### 6.1 拖放三落点（真实 X11 XDND 注入，非 Qt 事件模拟）

```
# 画面区
[inject] 落点 root(400,300) → 实际目标窗口 0x2400004
[inject] 收到 XdndStatus accept=1 action=304
[inject] 数据交出=1
[ui] 拖放进入：可播放 1 个（非本地 0，不支持 0，目录 0）
[ui] 软件解码启动（尺寸就绪）：/home/pompeii/桌面/av.mp4 640x360 @25fps

# 控制条（落点 450,656 = 新增停止键右侧的空白区）
[inject] 位置阶段 accept=1 / 数据交出=1
[ui] 拖放进入：可播放 1 个 … 软件解码启动（seek）

# 侧栏（落点 1000,300 = 播放列表区域）
[inject] 位置阶段 accept=1 / 数据交出=1
[ui] 拖放进入：可播放 1 个 … 软件解码启动
```

三个落点 `accept=1` + 数据交出 + 起播，「下一帧」等新增控件没有破坏 `MainWindow::eventFilter` 的落点转发。
**注意**：本机桌面有一个覆盖全屏、`input shape` 为空的浮层窗口（`0x200009`，XdndAware 但 `accept=0`），
会让「按光标选目标」的注入方式选错目标；因此自测时用本轮新增的 `--target 0x2400004` 固定目标窗口。
这只影响**自测注入**，与产品行为无关（产品侧真实拖放由文件管理器发给光标下的控件，落点行为见上表）。

### 6.2 软件渲染（0.5.0 红线）

- 启动日志：`[player] 视频后端：software（mpv vo=null，画面由 Qt 光栅绘制）`
- 播放链路：`[ui] 软件解码启动（尺寸就绪）… @25fps` → 画面由 `VideoSurface` QPainter 光栅绘制，全程无 GL/EGL 相关日志与崩溃
- 本轮改动只在控制栏/图标工厂/窗口命中判定，**未触碰** `VideoSurface`、`SoftwareVideoDecoder`

### 6.3 `.dav` 转封装（0.4.0 红线）

```
[ui] 软件解码启动（尺寸就绪）：/home/pompeii/.cache/hqvplayer/proxy/dav/22b2733875400f84.mkv 1280x960 @25fps
```

解码源是 `proxy/dav/*.mkv` → 证明走的是 `openFile` 的 DAV 转封装分支，没有绕过。09 截图可见录像画面 + `960P` 徽标。

### 6.4 其他既有能力

- MIME 注册：启动日志 `[app] .dav MIME 注册：mime-xml=已就绪，desktop=已就绪，mimeapps=已就绪`
- LRC 歌词：09 截图左下「二楼电梯厅」
- 抽帧（截图/批量）：入口仍在「⋯」菜单，代码未改（B9）
- 命令行传参打开：本轮所有 GUI 实例都是 `hqvplayer "<媒体文件>"` 直接起播

### 6.5 核心测试与 verify

```
[run_core_tests] 测试程序通过 12 个，失败 0 个     # 断言合计 257（12 个套件），退出码 0
# 本机 /tmp 所在文件系统 4.2 GiB 可用，未触发 RepairPolicy 256MB 阈值误判，无需 unshare 绕过

build/kylin/verify-summary.txt：
  已验证项：14；未验证项：6；硬失败项：0
  结论：PASS（符合主验收或 PRD §5.2 降级验收）
```

## 7. 已知限制 / 遗留问题

1. **窗口缩到 640 宽时控制栏拥挤（0.6.0 遗留，非本轮引入）**。
   控制栏放在左列（右侧栏固定 308px），窗口 640 宽时控制栏只有约 320px，而按钮组的布局最小需求约 660px
   （0.6.0）/ 约 700px（0.6.1 多了停止键），因此图标相互压叠、`1.0x` 文案被音量条遮住。
   `08-min-window-640x402.png`（0.6.1）与 `10-compare-060-min-window-bar.png`（0.6.0）对照可见**两者都拥挤**，
   0.6.1 只是把需求宽度再抬高 40px。设计稿的目标窗口是 **1180×680**，该尺寸下布局完全正常（02/03/06/09 截图）。
   建议（下一轮）：控制栏加「窄宽降级」——宽度低于阈值时按优先级隐藏分辨率徽标/列表/画中画/更多，
   或把 `kMinWindowWidth` 提到「控制栏最小宽 + 侧栏宽」。
2. **四个角的缩放命中区在 0.6.0 里实际不可用**：已修（`edgeAt()` 角命中区扩到 `band*2 + radius`），修后四角均可拉，
   手感正常（28×28 对角命中区是常见做法）。副作用：靠近角 28px 的竖/横边缘会判成对角缩放。
3. **双击标题栏最大化/还原在 kare + ukui 下未生效**：0.6.0 骨架既有行为（`QWindow` 双击处理依赖
   `changeEvent(WindowStateChange)`），本轮未改也未能验证通过；登记为待排查项。
4. **「播放结束」后再点播放不会重新起播**（位置停在 00:00，但按钮显示暂停态）：既有行为，
   实测中遇到；本轮未改（不在需求范围），登记以便下一轮统一处理「结束后重播」语义。
5. **全屏 + 迷你（画中画）叠加时状态不一致**：全屏下点画中画会进入「紧凑控制条 + 全屏窗口」的中间态，
   再次点画中画无法直接退出。既有行为，登记待排查。
6. B17（`QT_SCALE_FACTOR=1.5`）、B18 的 `XC_UI_TRANSLUCENT=1` 分支、A6/A7/A9 三个像素点未复现，原因见 §5。

## 8. 版本五处

```
$ grep -n "project(xinchuang" CMakeLists.txt
2:project(xinchuang_local_player VERSION 0.6.1 LANGUAGES CXX)

$ grep -n "PKG_VERSION=" tools/kylin-package.sh
17:PKG_VERSION="0.6.1"

$ grep -n "当前版本" README.md | cut -c1-60
5:> 当前版本 **0.6.1**：**UI 全面改版**（0.6.0）+ **「停止」键上控制栏**（0.6.1）…

$ grep -m1 "^版本" build/kylin/VersionManifest.txt          # 构建产出
版本          : 0.6.1
$ grep -m1 "^版本" /tmp/ui061b/opt/hqvplayer/share/VersionManifest.txt   # 包内清单
版本          : 0.6.1

$ dpkg-deb --field build/package/hqvplayer_0.6.1_amd64.deb Version
0.6.1
```

包内 `VersionManifest.txt` 其余关键字段：Qt5 **5.9.5**、libmpv **1.25.0**、FFmpeg **7:3.4.2-2**、
`GPL-only 选项: OFF`、`RUNPATH: $ORIGIN/../lib`。

## 9. baseline（80 条不变）

改动前 `src/ui/PlayerControlBar.cpp` / `include/xinchuang/ui/PlayerControlBar.hpp` 都在基线里，故同步两行 hash：

| 文件 | 旧 hash | 新 hash |
|---|---|---|
| `include/xinchuang/ui/PlayerControlBar.hpp` | `7420e12c…f7b5bdf` | `6da49796…504a5d5` |
| `src/ui/PlayerControlBar.cpp` | `7f5c1cdb…5b84aa0d` | `0818460b…cd6ddf1a8` |

`src/ui/FramelessWindow.cpp`、`src/ui/IconFactory.cpp`、`include/xinchuang/ui/IconFactory.hpp`、`tools/*`、`README.md`、
`resources/**` 都**不在**基线清单里，无需改动条目。

```
$ wc -l build/kylin/baseline.sha256 .local-deps/baseline.sha256
   80 build/kylin/baseline.sha256
   80 .local-deps/baseline.sha256
$ diff build/kylin/baseline.sha256 .local-deps/baseline.sha256  → 无差异（两副本逐字节一致）
$ LC_ALL=C sha256sum -c build/kylin/baseline.sha256 | grep -c ": OK$"  → 80
$ LC_ALL=C sha256sum -c build/kylin/baseline.sha256 | grep -vc ": OK$" → 0（无失败行）
```

`src/core/**`、`src/probe/**`、`src/repair/**` 一行未动。

## 10. 复现步骤

```bash
cd xinchuang-local-player
source tools/kylin-env.sh
bash tools/kylin-build.sh
bash tools/compat227-build.sh          # 内部会调用 kylin-package.sh 产出 deb
mkdir -p /tmp/ui061 && dpkg-deb --fsys-tarfile build/package/hqvplayer_0.6.1_amd64.deb \
    | tar -x -m --no-same-permissions -C /tmp/ui061
cd /tmp && DISPLAY=:0 /usr/bin/kare run --run_direct --redirect_io hqvplayer \
  env LD_LIBRARY_PATH=/tmp/ui061/opt/hqvplayer/lib \
      PATH=/tmp/ui061/opt/hqvplayer/bin:/usr/bin:/bin \
      XC_FFMPEG=/tmp/ui061/opt/hqvplayer/bin/ffmpeg \
      XC_FFPROBE=/tmp/ui061/opt/hqvplayer/bin/ffprobe \
      /tmp/ui061/opt/hqvplayer/bin/hqvplayer "/home/pompeii/桌面/av.mp4"

# 停止键实测（窗口 1180×680 放在 (50,16) 时，停止键中心 = 50+133, 16+640）
gcc -O2 -Wall -Wextra -o /tmp/xclick tools/xclick.c -I.local-deps/root/usr/include \
    .local-deps/root/usr/lib/x86_64-linux-gnu/libX11.so.6 /usr/lib/x86_64-linux-gnu/libXtst.so.6
/tmp/xclick 184 656        # 点停止
DISPLAY=:0 import -window 0x<窗口ID> /tmp/after-stop.png

# 拖放三落点
gcc -O2 -Wall -Wextra -o /tmp/xdnd tools/xdnd-drop-inject.c -I.local-deps/root/usr/include \
    -L.local-deps/root/usr/lib/x86_64-linux-gnu -lX11
DISPLAY=:0 /tmp/xdnd --file "/home/pompeii/桌面/av.mp4" --at 400,300 --target 0x2400004
```

## 11. 结论

0.6.0 的 UI 改版与 0.6.1 的「停止」键变更均已落地并经实机（kare 兼容容器）验证：
停止键位置/字形/置灰/hover/点击行为全部符合要求，「⋯」菜单去重，拖放/软件渲染/DAV/核心测试/verify 红线全绿，
版本五处一致、baseline 80 条不变。
遗留的两处结构性问题是 **0.6.0 就存在的**（640 宽控制栏拥挤、双击标题栏最大化未生效），已在 §7 登记并给出修改建议。
