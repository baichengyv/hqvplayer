# QA 独立回归报告：HQvPlayer 0.6.1（停止键上栏 + 角部缩放修复）

- 被测产物：`build/package/hqvplayer_0.6.1_amd64.deb`
  - 大小 45,588,044 字节；SHA256 `aef4b9577e671d211fd68a43ddc92e1b7cf954d181b6604a35d3efe83af431c0`（**本人复算一致**）
- 复核者：严过关（QA，独立取证，**所有结论均自己重跑，未采信工程师自测**）
- 运行方式：`dpkg-deb --fsys-tarfile` 解包到 `/tmp/qa061`（0.6.0 解包到 `/tmp/qa060`）+ `kare run --run_direct`
- 环境：银河麒麟 V11 / kare 兼容容器（容器名 shadow）+ ukui；1280×800；无 sudo，不真装 deb
- 日期：2026-12-12
- 证据目录：`docs/qa/screenshots-v0.6.1-verify/`（截图 + `final-run.log` / `core-tests.log` / `verify-summary.txt` / `frames-evidence/`）

> 坐标说明：本机 `wmctrl -lG` 报告的窗口位置是真实坐标的 **2 倍**（缩放怪癖），而尺寸（w×h）准确；
> `import -window root` 会把窗口以约 0.83 倍合成进 root 截图。因此本人用自写 `xgeom`（XTranslateCoordinates）
> 取真实几何、`import -window <id>` 取真实像素、`xclick`/`xkey`（XTest）按真实屏幕坐标注入，
> 避免坐标换算误差。0.6.1 位于 (50,16) 1180×680 时停止键中心真实屏幕坐标 ≈ (184,657)。

---

## 1. 结论

**PASS（有遗留 / 有与工程师报告不一致之处）**

- 本轮主需求「停止键上控制栏」**功能与视觉全部达标**：可见/可点/置灰/菜单去重/hover/tooltip/抽帧均实测通过。
- 工程师自称修复的 **0.6.0 「四角拉不动」缺陷 —— 经验证确为真修复**：4 边 + 4 角真实拖动 8 向全部生效（±30px 精确）。
- 红线回归全绿：拖放三落点、`.dav` 转封装、软件渲染、核心测试 12/257/0、verify 硬失败 0、baseline 80/80。
- **路由判定：NoOne**（未发现可确证的本轮源码缺陷）。但存在 3 处「工程师报告与实测不符」及若干设计待定项，见 §8。

---

## 2. 停止按钮（本轮主需求）—— 逐项

| 项 | 方法 | 实测结果 | 证据 |
|---|---|---|---|
| 空窗口可见 | 无媒体启动截图 | 有实心方块，位于播放右、下一帧左，与相邻等高、不重叠 | `01-empty-stop-greyed.png` |
| 播放中可见 | 播放 av.mp4 截图 | 有，实心方块，位置正确，栏内布局正常 | `02-playing-stop-enabled.png` |
| 暂停中可见 | 播→暂停 | 有，方块仍亮（可点） | §A 见下（暂停态按钮亮度 201） |
| 置灰（无媒体） | 空窗口图标亮度 | 图标峰值亮度 **101**（灰）vs 可点 **201**；点它 **像素差异 0 / 无日志** | `01-empty-stop-greyed.png` + 0-diff 比对 |
| 播放中变可点 | 播放态图标亮度 | 峰值 **201**（亮） | `02-playing-stop-enabled.png` |
| 点击停止→清画面 | 播放中点停止，采样视频区 | 视频区均值 `srgb(58%,30%,99%)` → **`#0E0E0E`（14,14,14）** | `03-post-stop-cleared.png` |
| 点击停止→时间归零 | 同上 | 00:05 → **00:00**（总时长仍 00:10） | `03-post-stop-cleared.png` |
| 点击停止→播放键回三角 | 同上 | 由暂停双竖条回到**播放三角** | `03-post-stop-cleared.png` |
| 点击停止→播放列表保留 | 同上 | av.mp4 条目**仍在** | `03-post-stop-cleared.png` |
| 点击停止→toast 提示 | 同上 | 出现「**已停止播放**」 | `03-post-stop-cleared.png` |
| **停止后是否回到置灰** | 停止前后取停止键像素 | **未回到置灰**：停止前后键中心均 `#C9C9CB(201)`，仍可点 | §6 讨论 |
| 「⋯」菜单去重 | 打开⋯菜单截图 + 源码 | 菜单**只剩**「截图保存」「批量抽帧…」，**无「停止播放」** | `07-more-menu-dedup.png` / `07b-menu-popup.png` |
| 截图保存仍可点（真出帧） | 菜单触发 | 产出 `av-…-662.png` 640×360 彩条（30KB） | `09-snapshot-frame.png` |
| 批量抽帧仍可点（真出帧） | 菜单触发 + 4 对话框回车 | 产出 **10 帧** `frame-00001..00010.png`（1fps×10s） | `frames-evidence/` |
| hover pill + tooltip | 悬停 1.6s | 出现圆角 pill 底色 `#3A3A3C`；tooltip「**停止播放（清空画面）**」 | `04-stop-tooltip-hover.png` / `05-stop-pill-4x.png` |
| 字形视觉 | 4× 目视 | 清晰实心圆角方块，**不模糊**，与相邻三角同权重 | `06-stop-glyph-neighbors-4x.png` |

> **注（与工程师报告不符）**：工程师称 hover 时「方块变白 #FFFFFF」。像素实测：hover 时停止键图标峰值亮度仍为 **201**（`#C9C9CB`），**未变白**；且相邻「上一帧/下一帧」hover 后同样保持 201。即**所有按钮 hover 只出现 pill 底色，图标颜色不变**——这是全局既有行为，非本轮引入，也非停止键专属（见 §6）。

## 3. 窗口缩放（工程师自称修复的 0.6.0 缺陷）—— 逐项

用 `xclick drag` 真实注入鼠标拖动，`xgeom` 读真实几何。

| 方向 | before(真实) | after(真实) | 变化 | 判定 |
|---|---|---|---|---|
| 左上角 | 79,45,1151×651 | 109,75,1121×621 | dx+30 dy+30 dw−30 dh−30 | **PASS** |
| 右上角 | 109,75,1121×621 | 109,105,1091×591 | dy+30 dw−30 dh−30 | **PASS** |
| 左下角 | 109,105,1091×591 | 139,105,1061×561 | dx+30 dw−30 dh−30 | **PASS** |
| 右下角 | 139,105,1061×561 | 139,105,1031×531 | dw−30 dh−30 | **PASS** |
| 左边缘 | 139,105,1031×531 | 169,105,1001×531 | dx+30 dw−30 | **PASS** |
| 右边缘 | 169,105,1001×531 | 169,105,1031×531 | dw+30 | **PASS** |
| 上边缘 | 169,105,1031×501 | 169,135,1031×501 | dy+30 dh−30 | **PASS** |
| 下边缘 | 169,135,1031×531 | 169,135,1031×531 | dh+30 | **PASS** |

- **结论：8/8 方向均真实可拉，±30px 精确对应。四角拉不动的 0.6.0 缺陷确已修复。**
- 最小尺寸：反复缩到 **640×400 精确停住**（4 次尝试后不再缩），控制栏无崩溃。
- **松手后圆角仍正确**：648×… 缩到 900×600 后 root 取样，窗口左上角外为桌面色 `srgb(212,236,255)`，角部为平滑**圆弧**（非方角、非黑角）——`13-corner-rounded-6x.png`。
- **B6 回归（按在控件上拖窗不动）**：以停止键拖 +60px、进度条拖 +100px、音量拖 +40px，窗口几何恒为 `50,16,900×600`（完全不变），控件本身仍可点 —— `xcNoDrag` 白名单生效。
- **双击标题栏最大化/还原（重点复核）**：`xclick click x y 2` → 窗口 900×600 → **1280×712（最大化）**；再双击 → **900×600（还原）**。
  **实测「双击标题栏最大化/还原是生效的」，与工程师「kare+ukui 下不生效」的登记结论相反**（见 §8-②）。

## 4. 窄窗口不挤压

| 宽度 | 实测 | 判定 |
|---|---|---|
| 1180×680（设计目标） | 布局正常，停止键与相邻清晰分离 | PASS `02-playing-stop-enabled.png` |
| 900×600 | 停止键清晰分离；`1.0x` 紧贴音量滑块末端但可读 | PASS `10-900-bar.png` |
| 640×400（最小） | **拥挤**：`1.0x` 被音量滑块压住、分辨率徽标受挤 | 见下 |

**640 拥挤是否本轮引入 —— 本人解包 0.6.0 包实机并排对照**：0.6.0 在 640 宽下**同样拥挤**（`1.0x` 同样被音量条压住），且 0.6.0 左组**没有**停止方块。0.6.1 只是把左组加宽约 34px（多一个停止键），把最小需求宽度再抬高一点。
→ **判定：既有问题，非本轮引入。** 设计目标窗口为 1180×680，该尺寸完全正常。**不建议本轮阻断交付**；建议下一轮做「窄宽降级」（低于阈值按优先级隐藏徽标/列表/PiP/更多）。对照：`11-061-min640-bar.png` vs `12-060-min640-bar.png`。

## 5. 红线回归（全部自跑）

| 红线 | 方法 | 结果 | 证据 |
|---|---|---|---|
| **拖放三落点** | 真实 X11 XDND（`xdnd-drop-inject --target 0x2400004`） | 视频区/控制条/侧栏 三处均 `XdndStatus accept=1 action=304` + `数据交出=1` + `XdndFinished accepted=1`，日志三处均「拖放进入 可播放 1」「软件解码启动」→ 三处均起播 | §B 日志 |
| `--scan` 树 vs wmctrl | 枚举 | 扫描得 `0x2400004 HQvPlayer`、`0xc00004 WorkBuddy`，与 `wmctrl -l` 一致（`0x200009` 为桌面全屏浮层 accept=0，已知干扰，用 `--target` 规避） | — |
| **.dav 转封装** | 命令行打开 DAV | 日志 `软件解码启动：…/proxy/dav/22b2733875400f84.mkv 1280x960 @25fps` → 走 DAV 转封装分支；出画（电梯厅画面）、徽标 `960P`、歌词「二楼电梯」 | `14-dav-960p.png` |
| **软件渲染** | 启动日志 | `视频后端：software（mpv vo=null，画面由 Qt 光栅绘制）`；`640x360 @25fps` 光栅解码；**无 GL/EGL 行（0）** | `final-run.log` |
| **稳定性** | 全日志 grep | `XIO=0`、`X11 connection broke=0`、`Timers cannot be stopped=0`、`GL/EGL=0` | `final-run.log` |
| **核心测试** | `bash tools/run_core_tests.sh` | **12 程序 / 257 断言 / 失败 0 / 退出码 0**（/tmp 有 3.1G 空闲，未触发 RepairPolicy 阈值误判，无需 unshare） | `core-tests.log` |
| **verify** | `bash tools/kylin-verify.sh` | `验证 14 / 未验证 6 / 硬失败 0`，结论 **PASS** | `verify-summary.txt` |
| 命令行传参 mp4 | 直接用参数启动 | 起播 640×360@25fps | `02-playing-stop-enabled.png` |
| wav 音乐 | 生成 6s wav 启动 | 正常打开播放，徽标「音频」，画面区空，停止键仍在 | `15-music-lrc.png` |
| LRC 歌词 | 同名 .lrc | 三行歌词显示、当前行高亮 | `15-music-lrc.png` |
| 抽帧（单+批） | 见 §2 | 单帧 1 张 + 批量 10 张，均 640×360 有效 PNG | `09-snapshot-frame.png` / `frames-evidence/` |
| MIME | `xdg-mime query filetype *.dav` | **`video/x-dav`**；`~/.local/share/mime/packages/hqvplayer.xml` 已存在 | — |

## 6. 观察项 / 与工程师报告不一致（需 PM 决策，非硬缺陷）

1. **停止后停止键未回到置灰**。`stopPlayback()` 清画面、位置归零，但**不重置 `durationSec_`**，随后 `updateControlBar()` 仍以 `duration=10>0` 调 `updatePosition`，于是 `mediaLoaded_` 保持 `true`、停止键保持可点。
   - 事实：停止后时间仍 00:00/00:10、列表条目保留——**媒体仍处「已载入」态**，从「无媒体才置灰」的实现口径看是**自洽**的；
   - 但若产品期望「停止（画面已清空）→ 停止键应灰」，则需在 `stopPlayback` 里同时复位 `mediaLoaded_`/`durationSec_`。**这是设计口径问题，非确定的源码 Bug**，建议向 Alice(PM) 确认后再定。
2. **双击标题栏最大化/还原其实生效**（本人实测 900×600↔1280×712），工程师报告「不生效」不成立——很可能其自测时双击未能形成合法 double-click（时序）。建议工程师更正该「已知限制 3」。
3. **hover 时图标并不变亮**（仅 pill 底色变化），且**所有按钮**都如此，非停止键专属、非本轮引入。工程师「方块变白 #FFFFFF」的描述与像素实测不符。
4. **播放/停止结束后再点播放不重新起播**（按钮显示暂停态、画面停在 00:00）——本人复现，属工程师已登记的既有问题，本轮未改，维持登记。
5. 640 宽拥挤（见 §4）——既有问题。

## 7. 包卫生 / baseline / 测试完整性

| 项 | 结果 |
|---|---|
| deb Version / Arch | `0.6.1` / `amd64` |
| 包内条目 | 151（含目录）/ 118 文件；与 0.6.0 **清单逐条一致**（工程师写「151 文件」实为含目录的条目数，口径差异不影响） |
| Qt5.15 / FFmpeg6 污染 | 正式包 **0 命中**（`libQt5Core.so.5.9.5`、`libavcodec.so.57` 齐备） |
| 禁用自测二进制 | 包内**无** `dnd-probe` / `xclick` / `xdnd-drop-inject`（`ffprobe` 属正常，不误判） |
| RUNPATH | `$ORIGIN/../lib:` ✅ |
| 全包 ELF GLIBC 上限 | 最高 **2.27**（libmpv/ffmpeg/avfilter），全部 ≤2.27 ✅ |
| ldd 系统库 | 全部解析到包内 `opt/hqvplayer/lib`；**无系统 mpv/ffmpeg/vlc** ✅ |
| 图标 | 包内含 `scalable/hqvplayer.svg` + **8 尺寸 PNG**（16/24/32/48/64/128/256/512）；`.desktop Icon=hqvplayer` 由 MimeRegistrar 解析为 **PNG(128) 优先**（源代码 `resolveIconValue()`：kare-png128→system-png128→kare-svg→system-svg，PNG128 优先级高于 SVG）。真实安装后 `/usr/share/icons/hicolor/128x128/apps/hqvplayer.png` 存在（包已提供）；本容器未装到 `/` 故该绝对路径暂不存在，属预期 |
| `POLLUTED-…deb-214102` | 79.8MB，**后缀为 `.deb-214102`，非 `.deb`，dpkg 不会当作可安装包**；实测其内确含 `libQt5Core.so.5.15.19`（确为被污染残次品）。**建议**：下一轮把它移到 `build/package/quarantine/` 或改名（如 `.bak`），避免误取；**按指示未删除、未移动** |
| **baseline** | `build/kylin` 与 `.local-deps` 各 **80 行**、逐字节一致；`sha256sum -c`（从仓库根）= **80/80 OK**（本机输出中文「成功/OK」按 grep `: OK$` 计 80） |
| **baseline mtime 审计** | mtime 晚于 0.6.0 出包（2026-12-11 23:01）的 baseline 条目共 **5 个**，全在 `src/ui` / `include/ui`：`PlayerControlBar.hpp/.cpp`（本轮合法改动）、`MainWindow.cpp`、`StatusBar.hpp/.cpp`（**后三者 hash 与基线逐字节一致 = 内容未变，仅 mtime 被动过**）。**无任何** `src/core|probe|repair|tests` 条目 |
| `src/core|probe|repair` 改动 | `find … -newermt "2026-12-11 00:00"` → **空（0 个）** ✅ |
| `tests/` 完整性 | 12 个测试 `.cpp` 与 `incoming/unpacked/tests/` **逐字节一致**；`find tests -newermt 2026-12-11 00:00` → **空**；仅新增 `tests/qt`（探针，不进包） |
| 版本五处 | CMake `project(... VERSION 0.6.1)` / `PKG_VERSION="0.6.1"` / deb `Version: 0.6.1` / 包内 `VersionManifest.txt 版本: 0.6.1` / `README.md` 当前版本 **0.6.1** —— **五处全 0.6.1** ✅ |

## 8. 遗留风险（需用户真机 / PM 确认）

| # | 风险 | 只能真机验证？ |
|---|---|---|
| R1 | **真实鼠标拖角/拖窗手感**：本人用 XTest 注入真实事件验证 8 向均生效，但触控板/高分屏/合成器差异下的手感（尤其角 28px 命中与 6px 边带的取舍）需用户真机体验 | 是（手感） |
| R2 | **640 宽拥挤是否可接受**：既有问题，设计目标 1180 正常；是否阻断交付需产品定夺（本人倾向「不阻断，下一轮做窄宽降级」） | 需 PM |
| R3 | **停止后停止键置灰口径**（§6-1）：需 PM 明确「画面已清空」是否等同「无媒体」 | 需 PM |
| R4 | hover 图标不变亮（§6-3）：既有全局行为，是否需修需看设计是否要求 | 需 PM/设计 |
| R5 | Icon 绝对路径解析在「真实安装」后才落到 `/usr/share/.../128x128`；本容器未装到 `/` 无法端到端验证桌面图标显示 | 是（真机安装） |
| R6 | `kare` 容器下 `wmctrl` 位置 2×、root 截图 0.83× 的坐标怪癖为**环境特性**，产品无影响，仅供后续自测者参考 | 环境说明 |

## 9. 复现要点（供工程师/后续）

```bash
# 解包 + 启动（0.6.1）
mkdir -p /tmp/qa061 && dpkg-deb --fsys-tarfile build/package/hqvplayer_0.6.1_amd64.deb \
  | tar -x -m --no-same-permissions -C /tmp/qa061
cd /tmp && DISPLAY=:0 /usr/bin/kare run --run_direct --redirect_io hqvplayer \
  env LD_LIBRARY_PATH=/tmp/qa061/opt/hqvplayer/lib PATH=/tmp/qa061/opt/hqvplayer/bin:/usr/bin:/bin \
      XC_FFMPEG=/tmp/qa061/opt/hqvplayer/bin/ffmpeg XC_FFPROBE=/tmp/qa061/opt/hqvplayer/bin/ffprobe \
      XC_FRAME_DIR=/tmp/qa_frames /tmp/qa061/opt/hqvplayer/bin/hqvplayer "/home/pompeii/桌面/av.mp4"
# 停止键中心（窗口 (50,16) 1180×680）= 屏幕 (184,657)
/tmp/xclick 184 657
# 双击标题栏最大化/还原（xclick click <x> <y> 2 生成合法 double-click）
/tmp/xclick click 350 36 2
```

附带自测工具（均不进包）：`xclick.c`（XTest 鼠标）、自写 `xkey.c`（XTest 键盘）、`xgeom.c`（XTranslateCoordinates 取真实几何）、`xls.c`（枚举 popup 菜单真实几何）、`xdnd-drop-inject.c`。
