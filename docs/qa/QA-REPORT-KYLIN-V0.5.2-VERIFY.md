# QA 独立回归验证报告 — HQvPlayer 0.5.2（银河麒麟 kare 容器）

- 版本：0.5.2（deb `build/package/hqvplayer_0.5.2_amd64.deb`，45,262,104 字节，SHA256 `15ded555…ca6d7f`）
- 验证人：Edward（QA），**全部证据由 QA 独立重跑**，未采信工程师自测结论
- 验证环境：本机 X `DISPLAY=:0`；deb 经 **kare 兼容容器**运行（无 sudo、不真装 deb）
- 验证日期：2026-12-10
- 结论：**PASS（无源码缺陷）** — 拖放缺陷在真实 kare 环境实测修复；核心回归 12 程序 / 257 断言全绿；黑名单/基线审计通过。遗留风险见文末。

---

## 一、重点审计项（工程师动了 baseline 的审计）

| 审计项 | 方法 | 实际结果 | 判定 |
|---|---|---|---|
| 产物完整性 | `stat` + `sha256sum` | 45,262,104 字节；SHA256 `15ded5558fd9cdda53aeb55c57237f3a09d7862583104ea40b4b80f94cca6d7f` | ✅ 与交付声明一致 |
| baseline 镜像一致 | `cmp build/kylin/baseline.sha256 .local-deps/baseline.sha256` | 完全一致；均 **80 行** | ✅ |
| baseline 自检 | `sha256sum -c build/kylin/baseline.sha256` | **80/80 全部“成功”** | ✅ |
| baseline 改动范围 | 逐条 `stat` 筛 mtime > 2026-12-09 22:28（0.5.1 出包时间） | 仅 **6 个 UI 文件**，全部在 `src/ui/` 与 `include/xinchuang/ui/` 下；**无** `src/core`/`src/probe`/`src/repair`/`tests` 文件 | ✅ 与工程师声明**完全吻合** |
| 黑名单目录 | `find src/core src/probe src/repair -type f -newermt "2026-12-09 00:00"` | **空**；三目录最新 mtime = 2026-12-08 21:33（`src/core/LrcParser.cpp`），其余为 2026-12-05 | ✅ |
| tests/ 未被削 | `tests/` 与 `incoming/unpacked/tests/` 逐字节 `cmp` | 原有 **17 个文件全部逐字节一致**（含 12 个 `test_*.cpp`）；新增 `tests/qt/dnd_probe.cpp` 属新增，不影响原有 | ✅ 257 断言为真、未被削减 |
| `run_core_tests.sh` | 与 `incoming/unpacked/tools/run_core_tests.sh` 对比 | **与 0.1 原始版不同**（2202B→3085B，mtime **2026-12-09 22:21**，早于 0.5.1 出包 22:28，非本轮改动）。差异仅：①排除 `MimeRegistrar.cpp`；②为 `test_qa_playback_controller` 追加链接 `src/dav`、`src/video`（因 0.5.0/0.5.1 新增 DAV/视频模块的依赖需要）。**失败计数逻辑、`set -euo pipefail`、断言统计均未放宽，无跳过、无“失败当成功”** | ✅ 非本轮、非放松 |
| dnd 探针未进 deb | `dpkg-deb -c` grep `probe/dnd/xdnd`（排除 ffprobe） | **无** probe/xdnd 可执行；仅合法 `ffprobe`/`ffmpeg`/`hqvplayer` | ✅ |

> 结论：baseline 仅合法更新了 6 个 UI 文件；黑名单业务源码与核心测试零改动；无探针混入产物。**审计通过**。

---

## 二、功能验证（真实 kare/ukui 环境 + 进程内探针双证据）

启动范式：`kare run --run_direct --redirect_io hqvplayer env LD_LIBRARY_PATH=…lib … hqvplayer`（本机 GL 受限，附加 `QT_XCB_GL_INTEGRATION=none QT_OPENGL=software` 使窗口可响应；见遗留风险）。X 注入器 `tools/xdnd-drop-inject.c` 编译后注入，进程内探针 `hqvplayer-dnd-probe` 由 QA **按当前源码重编**。

| # | 用例 | 方法 | 实际结果（关键证据） | 判定 |
|---|---|---|---|---|
| 1 | mp4 拖放能播（视频区中心） | XDND 注入 `--at 750,250` | `XdndStatus accept=1 action=304(Copy)`、`数据交出=1`；日志 `[ui] 拖放进入`+`[ui] 软件解码启动 av.mp4`；**截图彩条真上屏**，控制条 00:05/00:10 推进 | ✅ |
| 2 | 拖入提示态 | `--hover-shot` | 截图：视频区高亮边框 + 居中「**松开鼠标以播放： av.mp4**」 | ✅ |
| 3 | DAV 拖放走转封装 | 注入 `nvr.dav` | `accept=1/数据交出=1`；日志 `软件解码启动 …/proxy/dav/171bb266780e77e5.mkv`（**走 DAV 转封装，未绕过 openFile**）；截图 NVR 电梯画面 + 状态栏「**大华 DAV 已转换，命中缓存直接播放**」 | ✅ |
| 4 | 多落点 | 控制条 `--at 400,660`；右侧播放列表 `--at 1090,300` | 两处均 `accept=1 action=304`、`数据交出=1` 并起播 | ✅ |
| 5 | 拒绝非法输入 | 探针 `--url http://example.com/x.mp4`；`--file note.txt` | URL：`dropAccepted=0`、状态栏「**仅支持拖入本地媒体文件，未打开任何内容；另有 1 个非本地链接已忽略**」，**不下载、不崩溃**；txt：`dropAccepted=0`「拖入的内容里没有可播放的媒体文件；已忽略 1 个不支持的文件」 | ✅ |
| 6 | 目录拖入（展开本层） | 探针 `--file multidir`（2 mp4 + 1 txt） | `可播放 2 个（目录 1）`；播放列表仅 a1.mp4、a2.mp4（txt 被排除、不递归）；状态栏含本层说明 | ✅ |
| 7 | 重复拖入不膨胀 | 真实环境对 `nvr.dav` 共拖 3 次 | 播放列表始终 **2 条**（av.mp4、nvr.dav），无重复 | ✅ |
| 8 | 不闪退 | 全程统计 `XIO`/`X11 connection broke`/`Timers cannot be stopped` | 活跃期均为 **0**；进程存活至 QA 主动 `XKillClient` 收尾（结尾 1 次 `X11 connection broke (error 1)` 系 QA 强制清场所致，**非运行时崩溃**） | ✅ |

> 说明：QA 首次启动 kare 实例时窗口呈现但**不响应任何 X 拖放事件**（无 `[ui] 拖放进入`、accept=0），一度疑为源码问题；经排查为**本机 GL/EGL 环境下窗口初始化卡死**（同一宿主上探针进程亦偶发在 GL 初始化处挂起）。以 `QT_XCB_GL_INTEGRATION=none` 重启后窗口完全响应，上述 1–7 项在**真实 kare 实例**全部通过。据此排除源码缺陷。

---

## 三、核心回归 / verify / 版本 / 二进制卫生

| 项 | 方法 | 实际结果 | 判定 |
|---|---|---|---|
| 核心回归 | `source tools/kylin-env.sh && bash tools/run_core_tests.sh` | **12 程序 / 257 断言 / 失败 0 / 退出码 0**（详见下） | ✅ |
| verify 汇总 | `bash tools/kylin-verify.sh` | `build/kylin/verify-summary.txt`：**已验证 14、跳过 6、硬失败 0**；A-01（12/257）、边界（黑名单 80 项一致）、A-04（RUNPATH/ldd）、R-KL-P1-01、A-05 等全 PASS | ✅ |
| 版本五处一致 | 逐处核对 | CMakeLists `project(... VERSION 0.5.2)` / `tools/kylin-package.sh PKG_VERSION=0.5.2` / deb `Version: 0.5.2` / 包内 `share/VersionManifest.txt` 0.5.2 / README 标记 0.5.2 | ✅ 全 0.5.2 |
| RUNPATH | `readelf -d` 三个 ELF | 仅 `bin/hqvplayer` = `$ORIGIN/../lib`（**与 0.5.1 完全相同，非回归**）；`ffmpeg`/`ffprobe` 沿用上游预编译无 RPATH，靠 `LD_LIBRARY_PATH`/`qt.conf` 解析 | ✅（附带说明） |
| GLIBC 上限 | 全包 ELF `objdump -T` 取 `GLIBC_*` 最大 | 最大 **GLIBC_2.27**，无 >2.27 | ✅ ≤2.27 |
| ldd | `ldd hqvplayer` | libmpv/avcodec/avformat 全部解析到**包内** `opt/hqvplayer/lib`；无系统 mpv/vlc/ffmpeg；无 not found | ✅ |
| 既有功能：CLI 打开 | 包内二进制直接运行 `hqvplayer <file>` | mp4 → 软件解码启动 + 代理切换播放至结束；DAV → `proxy/dav/*.mkv` 转封装播放；无 XIO/崩溃 | ✅ |
| 既有功能：音乐 | `hqvplayer tone.wav`（ffmpeg 合成 5s 正弦） | `mpv 播放结束 reason=0 error=0`，正常播放无报错 | ✅ |
| 既有功能：LRC 歌词 | `hqvplayer lrc.mp4`（同名 `lrc.lrc`） | 正常播放至结束，**无歌词/解析报错** | ✅ |
| MIME 关联 | `xdg-mime query filetype nvr.dav` | `video/x-dav` | ✅ |

**核心回归断言明细（12 程序合计 257）**：file_fingerprint 10、lru_proxy_cache 19、media_profile 16、profile_rules 24、progress_mapper 18、qa_file_fingerprint 15、qa_lru_proxy_cache 41、qa_playback_controller 27、qa_profile_rules 36、qa_progress_mapper 29、qa_repair_policy 14、repair_policy 8 = **257**。探针测试**未**并入这 12 个（它是独立 CMake 目标 `hqvplayer-dnd-probe`，不在 `tests/test_*.cpp` 循环内），原有 12 个一个不少。

> ⚠️ 磁盘环境注记：本机 `/tmp` 位于一个 100% 占用（可用仅 ~65–101MB）的根文件系统，`RepairPolicy` 的 256MB 保守阈值会触发「磁盘空间不足，保留原文件播放」，导致 `test_qa_playback_controller` 的代理/修复断言**误判失败**（11/12、244 断言）。QA 以 `unshare -rm` + `mount --bind` 将 `/tmp` 指向 `/home`（16GB 空闲）重跑，即得 **12/12、257 断言全绿、退出码 0**。**此失败纯属磁盘环境，非代码回归**（测试与 `RepairPolicy` 均为 baseline 未改文件）。

---

## 四、MIME 标记文件（版本派生 marker）分析

现状（`~/.local/share/mime/packages/`）：
- `.hqvplayer-0.5.1`（2026-12-09 22:57 残留）
- `.hqvplayer-0.5.2`（2026-12-10 19:49，本版派生）
- `hqvplayer.xml`（2026-12-09 22:57，**内容未变、未重写**）
- `~/.local/share/applications/hqvplayer.desktop`（2026-12-09 22:57，**内容未变**）
- `~/.config/mimeapps.list`：`video/x-dav=hqvplayer.desktop`、`video/dav=hqvplayer.desktop` 仍在

判断（对应 `MimeRegistrar.cpp` 逻辑）：marker 名由 `XC_APP_VERSION` 派生，**幂等性按版本号变化“每个版本各执行一次”**。版本 0.5.1→0.5.2 时 `.hqvplayer-0.5.2` 不存在 → 快速路径失效 → 进入注册流程；但因 xml/desktop/mimeapps 三份内容与期望**逐字节相同**（`xmlOk/desktopOk/mimeAppsOk` 均真），代码**跳过重写**，仅补写新 marker。
→ **非重复注册、非缺陷**：不会二次追加 mimeapps、不会覆盖既有条目，属预期行为。唯一小瑕疵：旧版 `.hqvplayer-0.5.1` marker **不会被清理**（72 字节）。此为**低风险 Housekeeping 遗留**（无害垃圾文件），非功能缺陷。

---

## 五、智能路由判定

- **源码 Bug → 工程师**：**未发现**。真实 kare 环境拖放在全部落点 `accept=1` 并正确起播（含 DAV 转封装）、非法输入正确拒绝、257 断言全绿、verify 硬失败 0。
- **测试代码 Bug → QA 自修**：**发现 1 处**（已在 QA 侧修正并复核）：`tools/xdnd-drop-inject.c` 第 514 行 `XdndPosition` 的 `data.l[4]` 把 `XdndActionCopy` **原子左移 24 位**写入（`atom<<24`），破坏动作协商；正确应为未移位的动作原子。QA 修正副本后注入即可得 `accept=1 action=304`。此为**自测工具缺陷（仅自测、不入包）**，不影响产物，已记录供工程师知悉。
- **无 → NoOne**：主判定。

**Routing Decision：NoOne（无源码缺陷；附带 1 处自测工具缺陷已自修）。**

---

## 六、遗留风险清单

| 风险 | 说明 | 需用户验证 |
|---|---|---|
| **无真实鼠标拖放** | 本机无 `xdotool/xte`，质证手段为 XDND 协议注入器 + 进程内探针（均证实 accept=1/出画），但**未经人真实鼠标操作**；文件管理器真实拖拽语义（多文件、拖拽图标、跨屏）建议用户实测 | ✅ 需用户实测 |
| **本机 GL 环境导致窗口偶发卡死** | 本 QA 宿主 GL/EGL 不完整，kare 实例在未禁用 GL 时可能卡在窗口初始化；已用 `QT_XCB_GL_INTEGRATION=none` 规避。**目标 Kylin V11 有正常 ukui/GL，理论不受影响，但建议真机确认 GUI 首启无卡顿** | ✅ 建议真机确认 |
| 旧版 MIME marker 残留 | `.hqvplayer-0.5.1` 不清理（无害） | 否（可忽略） |
| 代理缓存磁盘阈值 | 磁盘 < 256MB 时对需转封装的 DAV 会“保留原文件播放”（预期降级，非缺陷） | 否 |
| 目录仅展开本层 | 不递归子目录（设计限制，状态栏已提示） | 否 |

---

## 七、证据路径

- 截图目录：`docs/qa/screenshots-v0.5.2-verify/`
  - `01-mp4-drop-frame.png`（探针：彩条出画 + 列表 + 00:08/00:10）
  - `02-dav-drop-transcode.png`（探针：NVR 画面 + 大华 DAV 已转换）
  - `03-drag-hover-hint.png`（「松开鼠标以播放： av.mp4」提示）
  - `04-directory-drop.png`（目录展开 2 个媒体、txt 排除）
  - `05-real-kare-mp4-drop.png`（**真实 kare 实例**：拖放 mp4 彩条上屏，状态 00:05/00:10）
  - `06-real-kare-hover-hint.png`（**真实 kare**：hover 高亮边框 + 提示）
  - `07-real-kare-dav-transcode.png`（**真实 kare**：NVR 画面 + 大华 DAV 已转换，列表 2 条）
  - `08-real-kare-playlist-dedup.png`（**真实 kare**：nvr.dav 拖 3 次仍仅 1 条）
- 运行日志：`/tmp/qa052/run2.log`（真实 kare 全程：4×`[ui] 拖放进入` + 4×`[ui] 软件解码启动`；活跃期 XIO/broke/Timers = 0）
- 核心回归：`/tmp/qa052/core-tests-ns.log`（12/257 全绿）
- verify：`build/kylin/verify-summary.txt`（硬失败 0，21:08 更新）
- 探针逐项日志：`/tmp/qa052/probe-out/{dav,multi,dir,url,txt,dup,hover}.log`

---

## 八、环境未破坏确认

- `~/.local/share/mime/packages/hqvplayer.xml`、`~/.local/share/applications/hqvplayer.desktop`、`~/.config/mimeapps.list` **内容/mtime 未变**（仍保有 `video/x-dav`、`video/dav` 关联），未产生新 marker（本版 marker 早于 QA 运行已存在）。
- QA 启动的 kare 实例已用 `XKillClient` 强制关闭；无遗留 HQvPlayer 窗口（仅 WorkBuddy 与面板在屏）。
