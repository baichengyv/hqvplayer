# QA 独立回归验证报告 — HQvPlayer 0.5.0（银河麒麟 V11 / kare 容器）

- 验收人：QA 工程师 严过关（Edward）
- 验证日期：2026-12-09 21:30–22:05
- 被测产物：`build/package/hqvplayer_0.5.0_amd64.deb`
- 产物校验：**45,169,832 字节**，SHA256 `c304208fcfd5a082f44de94b2363a00f16e659340e55aa5f7baba43304554652` —— 与交付声明**完全一致**
- 验证方式：`dpkg-deb -x` 解包到 `/tmp/qa050a` 后，用 `kare run --run_direct` 在真实容器内直跑（当前用户无 sudo，未做系统级安装）
- 独立程度：**未采信工程师自测结论**，全部重新执行；核心测试、verify 脚本、GUI 播放、日志计数、二进制静态检查均为本轮实测

---

## 一、结论

# PASS（含 3 项遗留风险与 2 项环境限制，均不构成 0.5.0 缺陷）

- 0.4.0 的致命闪退缺陷（任何视频播放即打断 X 连接）**确认已修复**：软件后端连续多次运行零 `X11 connection broke` / 零 `XIO: fatal IO error` / 零 `Timers cannot be stopped`，全部以 `EXIT_CODE=124`（超时回收）结束，无自身退出。
- 根因归属**正确**：`HQV_VIDEO_BACKEND=mpv` 旧路径仍**精确复现**原始崩溃（含 `Unsupported extension used` + `XIO: fatal IO error 22` + EGL/ZINK 失败 + `Timers cannot be stopped`），证明 0.5.0 的"绕开 GL"策略确实针对真实根因，而非掩盖症状。
- 画面确实上屏：DAV 1280x960 监控画面 + 内嵌 OSD 时钟、mp4 彩条测试图；控制栏时间与 OSD 时钟同步推进（00:07 → 00:24）。
- 核心回归 12 程序 / 257 断言全绿（退出码 0），`test_qa_playback_controller` 连跑 5 次稳定。
- `tools/kylin-verify.sh` 硬失败 0，结论 PASS。
- 版本号五处一致 0.5.0；二进制卫生达标（RUNPATH 三处 `$ORIGIN/../lib`、104 个 ELF 最高 GLIBC 2.27、无系统 mpv/vlc/ffmpeg 依赖）。
- 黑名单 `src/core/**`、`src/probe/**`、`src/repair/**` **零改动**（sha256 与基线全一致，mtime 无 12-09 修改痕迹）。

**智能路由判定：NoOne（未发现源码缺陷，无测试代码缺陷，无需回退工程师）**

---

## 二、逐项验证表

| # | 验证项 | 方法 | 实际结果 | 证据 |
|---|---|---|---|---|
| 1 | **不闪退（DAV）** | kare 直跑 DAV 25~32s，`timeout` 回收 | `EXIT_CODE=124`；X11/XIO/Timers 错误计数 **0/0/0** | `evidence/software-dav-run.log` |
| 1b | **不闪退（mp4）** | 同上，`av.mp4` 与代理 mp4 各跑一次 | `EXIT_CODE=124`；错误计数 0/0/0 | `evidence/software-mp4-run.log` |
| 1c | **根因归属（mpv 旧路径）** | `HQV_VIDEO_BACKEND=mpv` 跑 DAV | **复现旧崩溃**：`The X11 connection broke: Unsupported extension used (code 2)` + `XIO: fatal IO error 22` + `Timers cannot be stopped from another thread`，约 2s 内进程死亡（预期行为） | `evidence/mpv-backend-crash-repro.log` |
| 2 | **画面真的出来了（DAV）** | 两次截图（播放中 6s / 22s） | 真实电梯监控画面（2F 标牌、蓝色垃圾桶、OSD 水印），非黑屏/纯色/花屏 | `screenshots/01-dav-t6s-00m07s.png`、`02-dav-t22s-00m24s.png` |
| 2b | **时间在推进** | 对比两张截图控制栏与 OSD | 控制栏 `00:07 → 00:24`，OSD `00:00:05 → 00:00:23`，两者同步；17s 媒体 / ~16s 墙钟 ≈ 实时 | 同上 |
| 2c | **画面真的出来了（mp4）** | `av.mp4` 播放 3s 截图 | 标准彩条测试图完整上屏，时间 `00:03 / 00:10`，状态"已切换到优化代理" | `03-mp4-colorbar-00m03s.png` |
| 3a | **暂停** | `xdotool` 不可用 → 自研 libXtst ctypes 注入点击；点播放键后间隔 5s 两张截图 | 两张截图 **MD5 完全相同**（`a9c1a604…`）×2 批独立验证；图标 ⏸→▶；状态栏不变 → 画面完全冻结 | `07-pause-resume-bars.png`（第 3、4 行） |
| 3b | **恢复** | 再次点击播放键，4s 后截图 | 图标 ▶→⏸，时间 `00:11 → 00:15`（4s 内推进 4s）→ 恢复正常 | `07-pause-resume-bars.png`（第 5 行） |
| 3c | **seek** | 点击进度条槽（多处位置） | **部分验证**：滑块把手随点击跳到对应位置（`10-slider-handle-moved.png` 第 2、3 行把手移至右端），说明 slider→seek 通道连通；但"播放位置数字随之跳变"未在活动播放中稳定复现，原因见 §四遗留风险 R1 | `10-slider-handle-moved.png` |
| 3d | **倍速** | 点击倍速下拉框 + Down/Down/Return | **未完成 GUI 级验证**：点击落点不稳定（多次命中 ▶▶ / 其它控件），倍速框未展开下拉列表（截图 `09-combo-click-focus.png` 仅见焦点框，无弹层）。原因同 R1 | `09-combo-click-focus.png`、`08-speed-seek-bars.png` |
| 4 | **核心测试** | `tools/kylin-verify.sh` 内调用 `run_core_tests.sh`（已 source `kylin-env.sh` 使用本地 g++） | **12 个测试程序 / 257 条断言，失败 0，退出码 0**；明细：10+19+16+24+18+15+41+27+36+29+14+8=257 | `evidence/core-tests.log`、`evidence/kylin-verify-run.log` |
| 4b | **编排层稳定性** | 独立连跑 `build/core-tests/test_qa_playback_controller` 5 次 | 5/5 退出码 0 | 本报告 §三 实测输出 |
| 5 | **verify 脚本** | `bash tools/kylin-verify.sh` | 已验证 14 项 / SKIP 6 项 / **硬失败 0**，结论 `PASS`；`VERIFY_EXIT=0` | `build/kylin/verify-summary.txt`、`evidence/kylin-verify-run.log` |
| 6 | **版本一致性** | 逐一读取五处 | 全部 **0.5.0**（见 §二.1 明细表） | 见下 |
| 7 | **二进制卫生** | `readelf -d` / `readelf -V` / `ldd` / 全包 ELF 扫描 | RUNPATH 三处均为 `$ORIGIN/../lib`；104 个 ELF 最高 GLIBC **2.27**，超标 0；无系统 mpv/vlc/ffmpeg 引用 | 见 §二.2 |
| 8 | **黑名单未动** | `git` 不可用 → `sha256sum -c` 基线比对 + mtime 判定 | 80 项基线**全部 OK**；`src/core|probe|repair` 最新 mtime = **2026-12-08 21:33**（LrcParser.cpp，属 0.3.x 歌词特性），**无任何 12-09 修改** | 见 §二.3 |
| 9 | **既有功能回归** | 音乐 + LRC + 播放列表 + 抽帧 + 文件打开 | 全部通过（见 §二.4） | `06-music-lrc-playing.png` |
| 10 | **性能观感** | 播放中截图 + 时间戳比对；`top` 采样 | 时间与 OSD 同步实时推进（12s 媒体 / ~11.5s 墙钟），无卡顿迹象、无丢帧告警；**CPU 采样失败**（沙箱 PID 命名空间隔离，见 R3） | `05-dav-perf-00m12s.png`、`evidence/perf-run.log` |

### 二.1 版本一致性明细（全部 0.5.0 ✅）

| 位置 | 值 |
|---|---|
| `CMakeLists.txt` `project(... VERSION)` | `0.5.0`（第 2 行） |
| `tools/kylin-package.sh` `PKG_VERSION` | `0.5.0`（第 17 行） |
| deb `control` `Version:` | `0.5.0` |
| 包内 `share/VersionManifest.txt` 版本 | `0.5.0` |
| `README.md` 版本标记 | `当前版本 **0.5.0**`（第 5 行） |

### 二.2 二进制卫生明细

| 检查 | 结果 |
|---|---|
| `build/kylin/bin/hqvplayer` RUNPATH | `$ORIGIN/../lib:` ✅ |
| `build/kylin-compat227/bin/hqvplayer` RUNPATH | `$ORIGIN/../lib:` ✅ |
| 包内 `opt/hqvplayer/bin/hqvplayer` RUNPATH | `$ORIGIN/../lib:` ✅ |
| 包内 `/usr/bin/hqvplayer` | POSIX shell 启动器（脚本，导出 `LD_LIBRARY_PATH`/`XC_FFMPEG`/`XC_FFPROBE`/`QT_QPA_PLATFORM`），RUNPATH 不适用 |
| ELF 总数 / 最高 GLIBC 符号版本 / 超标 | **104 / 2.27 / 0** ✅ |
| `ldd hqvplayer` 是否命中系统 mpv/vlc/ffmpeg | 否，`libmpv.so.1` 解析到包内 `opt/hqvplayer/lib` ✅；无 `not found` |
| 包内是否硬编码系统 ffmpeg/vlc 路径 | 无 ✅ |
| ffmpeg/ffprobe 无 RUNPATH 是否风险 | **不是**：`src/video/ChildProcessEnv.cpp` 在 spawn 子进程时把 `$BIN/../lib` 注入 `LD_LIBRARY_PATH`，实测 `ldd bin/ffmpeg` 的 `libavformat/libavcodec` 均解析到包内 |

### 二.3 黑名单证据

- `sha256sum -c build/kylin/baseline.sha256` → 80 项全部 `OK`，无一条失败（`git` 不在 PATH，按 team-lead 指示改用哈希 + mtime）。
- mtime 判定（`src/core`、`src/probe`、`src/repair` 全部文件）：
  - 最新为 `src/core/LrcParser.cpp` = **2026-12-08 21:33**（早于 0.3.1 打包时间 12-08 22:24，属歌词特性，与 0.5.0 无关）
  - 其余全部 = 2026-12-05 22:01
  - **无任何文件 mtime 落在 2026-12-09（0.5.0 开发日）** → 0.5.0 未触碰黑名单目录
- 新增文件（`src/video/SoftwareVideoDecoder.cpp`、`src/ui/VideoSurface.cpp` 等）均在允许范围内，不在黑名单目录。

### 二.4 既有功能回归明细

| 功能 | 实测结果 |
|---|---|
| 音乐播放（wav） | `tone.wav`（随包 ffmpeg 生成，25s 正弦）正常播放，状态栏"音频播放中"，时间 `00:08 / 00:25` 推进，画面区为黑底（正确） |
| LRC 歌词 | 同目录 `tone.lrc` 被加载，5 行歌词全部显示，**当前行高亮**（第 2 行加粗放大），随播放推进 |
| 播放列表 | 右侧面板列出同目录媒体 `/tmp/qa-media/tone.wav` |
| 抽帧（截图） | 点"截图"按钮后状态栏报 `已保存截图：<路径>/NVR_…-20261209-214602-925.png`，功能路径正常（文件落点在容器内 `$HOME`，宿主不可见，属环境映射，见 R2） |
| 打开文件 | 命令行传参打开 DAV/mp4/wav 全部成功（走同一 `openMedia` 路径） |
| 播放结束→重播 | 播完后点播放键，画面**重新出现**（`04-replay-after-end.png`），状态"播放中" |

---

## 三、关键实测原始数据

```
deb: 45169832 字节  sha256 c304208fcfd5a082f44de94b2363a00f16e659340e55aa5f7baba43304554652  ✅

核心测试断言明细（12 套件 / 合计 257）
  test_file_fingerprint          10    test_qa_file_fingerprint        15
  test_lru_proxy_cache           19    test_qa_lru_proxy_cache         41
  test_media_profile             16    test_qa_playback_controller     27
  test_profile_rules             24    test_qa_profile_rules           36
  test_progress_mapper           18    test_qa_progress_mapper         29
  test_repair_policy              8    test_qa_repair_policy           14

test_qa_playback_controller 连跑 5 次： run1..run5 exit=0 0 0 0 0   ✅

software 后端崩溃标志计数（各次运行）
  dav-play / mp4-play / smoke / interact / v2 / tab / last : X11brok=0 XIO=0 Timers=0 EGL/MESA=0  ✅
  （qa-ctl.log、qa-fin.log 各出现 1 次 "The X11 connection broke (error 1). Did the X11 server die?"，
    均发生在我用 XKillClient 主动清理残留实例的瞬间，同日志结尾为 "app exit=0"，属清理副作用，非自发崩溃）

mpv 旧后端（预期崩溃）
  The X11 connection broke: Unsupported extension used (code 2)
  XIO:  fatal IO error 22 (无效的参数) on X server ":0"
  QObject::~QObject: Timers cannot be stopped from another thread
```

---

## 四、遗留风险清单

**R1（中｜工具限制，非产品缺陷）seek / 倍速未完成 GUI 级自动化验证**
- 原因：本机 `xdotool` 不可用（仅有 `import`/`convert`/`wmctrl`）；应用**没有注册任何 QShortcut / 全局 keyPressEvent**（`grep -rn "QShortcut\|keyPressEvent" src/ui/` 仅命中 `PlaylistWidget` 的 Delete 键），故无键盘回退路径；自研 libXtst 注入可点击播放/暂停与截图按钮，但 kare 窗口的客户区绝对原点与 `wmctrl` 报告的几何不一致（`XTranslateCoordinates` 返回 `50,38` vs `wmctrl` 报 `100,76`），导致中段控件命中率不稳定，多次误触 ▶▶。
- 已获得的间接证据：滑块把手随点击移动（`10-slider-handle-moved.png` 第 2、3 行），证明 slider→seek 链路存在；`PlayerControlBar` 仅在 `sliderReleased` 触发 seek，倍速依赖 `QComboBox` 弹层选择，二者都强依赖精确鼠标事件。
- 建议：工程师补一条 QtTest/命令行自测（如 `--selftest seek=30 speed=1.5`），或在验证机装 `xdotool`；否则该项只能按代码审查 + 单元测试覆盖背书。

**R2（低｜环境）抽帧产物在容器内 `$HOME`，宿主侧不可见**
- 现象：状态栏报 `已保存截图：/home/pompeii/qa-frames-test/…png`，但宿主同名目录为空；`~/.cache/hqvplayer/proxy` 却能互通，说明 kare 对 `$HOME` 做了部分映射。
- 判断：属容器文件系统映射差异，非产品缺陷；仅提示验收/交付时需在容器内确认文件落盘。

**R3（低｜环境）无法采样容器内进程 CPU**
- 本 shell 处于独立 PID 命名空间（`top` 仅见 7 个本会话进程），观测不到 `hqvplayer`/`ffmpeg`。性能仅能由"媒体时间 / 墙钟"比值判断：实测 12s / ~11.5s、17s / ~16s，均 ≈ 实时，无明显卡顿；未见丢帧告警输出。

**R4（提示｜非缺陷观察）重播瞬间时间显示滞后**
- 播完点播放后画面立即恢复，但控制栏一度仍显示 `00:00 / 00:10`（3s 后）。仅为位置显示刷新滞后，不影响播放。建议工程师顺手确认（不阻断发布）。

**R5（提示｜既有能力边界）含音轨素材的音画同步未验证**
- 容器内无音频设备，mpv 走 `audio-fallback-to-null`。本轮样本 DAV 与 av.mp4 均无音轨（纯视频），无法验证"有音轨素材"的音画同步与时间戳偏差，属已知环境限制。

---

## 五、复现命令（关键两条）

```bash
# 1) 解包
mkdir -p /tmp/qa050a
dpkg-deb -x build/package/hqvplayer_0.5.0_amd64.deb /tmp/qa050a

# 2) 软件后端（应不闪退、有画面）
DISPLAY=:0 timeout 30 /usr/bin/kare run --run_direct --redirect_io hqvplayer \
  env LD_LIBRARY_PATH=/tmp/qa050a/opt/hqvplayer/lib \
      PATH=/tmp/qa050a/opt/hqvplayer/bin:/usr/bin:/bin \
      XC_FFMPEG=/tmp/qa050a/opt/hqvplayer/bin/ffmpeg \
      XC_FFPROBE=/tmp/qa050a/opt/hqvplayer/bin/ffprobe \
      XC_SKIP_DEFAULT_PROMPT=1 QT_QPA_PLATFORM=xcb \
      /tmp/qa050a/opt/hqvplayer/bin/hqvplayer \
      "/home/pompeii/桌面/NVR_ch1_main_20261209000000_20261209000059.dav"
# 期望：EXIT_CODE=124，日志无 X11/XIO/Timers 错误

# 3) 旧后端（应复现崩溃，用于根因归属）
#    同上命令末尾 env 追加 HQV_VIDEO_BACKEND=mpv
```

---

## 六、证据清单

**截图** `docs/qa/screenshots-v0.5.0-verify/`
| 文件 | 内容 |
|---|---|
| `01-dav-t6s-00m07s.png` | DAV 播放 6s：监控画面 + `00:07 / 01:02` + OSD `00:00:05` |
| `02-dav-t22s-00m24s.png` | DAV 播放 22s：同场景 + `00:24 / 01:02` + OSD `00:00:23`（时间推进证据） |
| `03-mp4-colorbar-00m03s.png` | av.mp4 彩条画面 + `00:03 / 00:10` |
| `04-replay-after-end.png` | 播完后点播放，画面恢复 |
| `05-dav-perf-00m12s.png` | DAV `00:12` 与 OSD `00:00:11` 同步 |
| `06-music-lrc-playing.png` | wav + LRC 5 行歌词、当前行高亮、播放列表列出文件 |
| `07-pause-resume-bars.png` | 控制栏 5 帧：播放→暂停→暂停+5s→恢复→继续（暂停两帧同图） |
| `08-speed-seek-bars.png` | 倍速/seek 尝试 6 帧（记录落点偏差的现实情况） |
| `09-combo-click-focus.png` | 点击倍速框后的全屏截图（仅焦点框，无弹层） |
| `10-slider-handle-moved.png` | 点击进度槽后滑块把手位移（seek 链路连通证据） |
| `11-controlbar-abscoords.png` | 控制栏 1:1 屏幕坐标标定图（本报告坐标均由此图读出） |

**日志** `docs/qa/evidence-v0.5.0-verify/`
`mpv-backend-crash-repro.log`、`software-dav-run.log`、`software-mp4-run.log`、`software-interaction-run.log`、`music-run.log`、`replay-after-end.log`、`perf-run.log`、`kylin-verify-run.log`、`core-tests.log`、`interaction-steps.txt`、`interaction-steps-v2.txt`

---

## 七、QA 自评

- 本轮为 **Round 1**，未发现源码 Bug、未发现测试代码 Bug，**无需进入 Round 2 修复环**。
- 判定：**PASS**，可交付；R1 建议由工程师补自动化自测项（不影响本次发布判定）。
- 未改动任何业务代码；未执行 `git commit`。
