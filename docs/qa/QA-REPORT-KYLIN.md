# xinchuang-local-player 银河麒麟 V11 移植 · 独立回归测试报告

> 测试人：QA 工程师 严过关（Yan）
> 测试性质：**独立回归验证**（不依赖工程师/自动脚本的既有结论，全部命令本轮实际执行并摘录原始输出）
> 测试环境：银河麒麟桌面操作系统 V11（`/etc/os-release`：`ID=kylin`、`VERSION_ID=v11`、`ID_LIKE=openKylin`），x86_64，`DISPLAY=:0` / `WAYLAND_DISPLAY=wayland-0` / `XDG_SESSION_TYPE=wayland`，用户 `pompeii`（无 sudo）
> 依据：`PRD-KYLIN-INCREMENT.md` §5（A-01~A-06 / §5.2 降级验收）、`IMPLEMENTATION-DESIGN-KYLIN.md` §0/§1/§8、macOS 基线 `QA-REPORT.md`（12 程序 / 257 断言）
> 补跑背景：昨日 `build/kylin/verify-summary.txt` 被中途中断（仅 7 行、停在步骤 2），本轮已完整重写并核验退出码

---

## 1. 摘要

| 指标 | 结果 |
|---|---|
| 全量 verify 退出码 | **0**（硬失败项 0） |
| 测试程序 | **12 个通过 / 0 失败**（本轮独立实测） |
| 断言总数 | **257**（12 个套件逐个相加，本轮独立实测） |
| `test_qa_playback_controller` 稳定性 | **5/5 退出码 0**（本轮独立实测） |
| 黑名单基线 | **62/62 项与改动前一致**（本轮独立 `sha256sum -c`） |
| 测试轮次 | 1 轮（无 FAIL、无路由项，无需第 2 轮） |
| **智能路由判定** | **NoOne**（主验收 A-01~A-06 通过；GUI 属 PRD §5.2 正当降级） |
| 降级验收是否成立 | **成立**（GUI 未构建系客观依赖 API 不兼容，非脚本 Bug，未改黑名单源码） |

---

## 2. 测试环境与命令（全部本轮实际执行）

| # | 命令 | 目的 | 退出码 |
|---|---|---|---|
| 1 | `source tools/kylin-env.sh` | 隔离环境自检 | 0 |
| 2 | `bash tools/kylin-verify.sh` | 补跑完整验证、重写摘要 | 0 |
| 3 | `bash tools/run_core_tests.sh` | 独立核对 12/257（不信 verify 结论） | 0 |
| 4 | `for i in 1..5; do ./build/core-tests/test_qa_playback_controller; done` | 独立核对稳定性 | 全部 0 |
| 5 | `sha256sum -c build/kylin/baseline.sha256` | 独立核对黑名单零改动 | 0（62 OK） |
| 6 | `grep` / `readelf` / `cat` 只读检查 | 降级日志、RUNPATH、版本清单、报错 | — |
| 7 | `bash tools/run_all_tests.sh`（env 内/外各一次） | 核对 A-02 跳过逻辑 | 见 §6 |

### 2.1 环境隔离自检（命令 1 真实输出，关键行）

```
[env] g++        -> .../.local-deps/root/usr/bin/g++ (12)
[env] cmake      -> .../.local-deps/root/usr/bin/cmake (cmake version 3.28.3)
[env] pkg-config Qt5Widgets -> 5.15.19 / mpv -> 1.107.0
[env] 运行时     -> XC_FFPROBE=/usr/bin/ffprobe XC_FFMPEG=/usr/bin/ffmpeg CACHE=/home/pompeii/.cache/xinchuang-local-player/proxy QT_QPA_PLATFORM=xcb
```

`g++`/`cmake` 解析到本地前缀、非系统路径；`CMAKE_PREFIX_PATH` 以 `.local-deps/root/usr` 开头；本地 g++ 完整版本 `g++ (openKylin 12.3.0-1ok3k0.1) 12.3.0`。

---

## 3. 补跑完整验证（命令 2）

`build/kylin/verify-summary.txt` 已由 7 行中断状态**完整重写为 26 行**，含全部 PASS/SKIP 行与末尾四行结论，退出码 **0**：

```
PASS | A-02 | 交付脚本静态扫描无提权/系统级安装模式
PASS | 边界 | 黑名单 62 项业务源码/文档与改动前基线一致（main.cpp 与 AppConfig.hpp 注释为豁免项）
PASS | A-01 | 测试程序通过 12 个、失败 0 个；断言合计 257（12 个套件）；退出码 0
PASS | A-01 | test_qa_playback_controller 连续 5 次运行全部退出码 0
PASS | A-04 | 屏蔽本地前缀后 CMake 仍配置成功并生成 core-tests，xc_core 构建通过
SKIP | R-KL-P1-01 | GUI 可执行文件构建 | ...（PRD §5.2）
PASS | R-KL-P1-02 | 本地前缀已解包 xcb 平台插件，QT_QPA_PLATFORM 默认 xcb 且可外部覆盖
PASS | A-05 | 版本清单包含 Qt5/libmpv/FFmpeg/编译选项/提交号五项
...（共 11 PASS / 7 SKIP）
已验证项：11；未验证项：7；硬失败项：0
结论：PASS（符合主验收或 PRD §5.2 降级验收）
```

无硬验收失败；退出码 0 与结论一致。`docs/kylin/KYLIN-ADAPTATION-NOTES.md` 同步被重写（时间戳 17:26），内容见 §7 诚实性审查。

---

## 4. A-01 独立核对（命令 3、4，不依赖 verify）

### 4.1 12 程序 / 257 断言（命令 3 原始输出摘录）

```
[run_core_tests] 运行 test_file_fingerprint ...
[test_file_fingerprint] 断言通过 10，失败 0
[run_core_tests] 运行 test_lru_proxy_cache ...
[test_lru_proxy_cache] 断言通过 19，失败 0
[test_media_profile] 断言通过 16，失败 0
[test_profile_rules] 断言通过 24，失败 0
[test_progress_mapper] 断言通过 18，失败 0
[test_qa_file_fingerprint] 断言通过 15，失败 0
[test_qa_lru_proxy_cache] 断言通过 41，失败 0
[test_qa_playback_controller] 断言通过 27，失败 0
[test_qa_profile_rules] 断言通过 36，失败 0
[test_qa_progress_mapper] 断言通过 29，失败 0
[test_qa_repair_policy] 断言通过 14，失败 0
[test_repair_policy] 断言通过 8，失败 0
[run_core_tests] 测试程序通过 12 个，失败 0 个
```
退出码 0。

逐程序断言相加（本轮独立求和）：

| 测试程序 | 来源 | 断言 | 失败 |
|---|---|---:|---:|
| test_file_fingerprint | 工程师 | 10 | 0 |
| test_lru_proxy_cache | 工程师 | 19 | 0 |
| test_media_profile | 工程师 | 16 | 0 |
| test_profile_rules | 工程师 | 24 | 0 |
| test_progress_mapper | 工程师 | 18 | 0 |
| test_repair_policy | 工程师 | 8 | 0 |
| test_qa_file_fingerprint | QA | 15 | 0 |
| test_qa_lru_proxy_cache | QA | 41 | 0 |
| test_qa_playback_controller | QA | 27 | 0 |
| test_qa_profile_rules | QA | 36 | 0 |
| test_qa_progress_mapper | QA | 29 | 0 |
| test_qa_repair_policy | QA | 14 | 0 |
| **合计** | **12 程序** | **257** | **0** |

与 macOS 基线 `QA-REPORT.md` 的 12/257 逐程序分布完全一致 → **A-01 PASS**。

### 4.2 编排层稳定性 5 次（命令 4 原始输出）

```
第 1 次：退出码=0 | [test_qa_playback_controller] 断言通过 27，失败 0
第 2 次：退出码=0 | [test_qa_playback_controller] 断言通过 27，失败 0
第 3 次：退出码=0 | [test_qa_playback_controller] 断言通过 27，失败 0
第 4 次：退出码=0 | [test_qa_playback_controller] 断言通过 27，失败 0
第 5 次：退出码=0 | [test_qa_playback_controller] 断言通过 27，失败 0
```

未观察到偶发失败 → **A-01（稳定性）PASS**。

---

## 5. 边界独立核对（命令 5）

- `build/kylin/baseline.sha256` 与 `.local-deps/baseline.sha256` 均 62 行、内容一致。
- 本轮独立执行 `sha256sum -c build/kylin/baseline.sha256`：**62 项全部成功**，无任何 `FAILED`。全部测试跑完后二次复核仍 62/62 OK。
- 覆盖范围（逐项核对基线清单）：`include/xinchuang/{core,probe,repair,player,ui}/**`、`src/core/**`（7 项）、`src/probe/**`（2 项）、`src/repair/**`（1 项）、`src/player/MpvPlayer.cpp`、`src/ui/**`（5 项）、`tests/**`（13 项）、**`src/app/PlaybackController.cpp`**、`tools/run_core_tests.sh`、`docs/product/**`、`docs/qa/QA-REPORT.md`、`docs/architecture/ADR-001~004`、两个空占位 toolchain——**均被覆盖，均未改动**。
- 豁免项核对：`src/app/main.cpp` 与 `include/xinchuang/app/AppConfig.hpp` **不在**基线中（`grep -c` = 0），符合设计 §1.2 / §10.5 的唯一豁免约定。
- 人工审阅 `src/app/main.cpp`：改动仅为 `XC_FFPROBE`/`XC_FFMPEG`/`XC_CACHE_DIR` → 既有 `AppConfig` 字段赋值 + `QCoreApplication::setApplicationName` + `QDir().mkpath()`，`PlaybackController`/`FfprobeRunner`/`FfmpegRepairer`/`MpvPlayer` 构造与基线一致，无播放/探测/修复/缓存算法变更。`AppConfig.hpp` 仅补字段注释，字段与语义未变。
- **结论**：黑名单边界真实有效，业务源码零改动成立。

---

## 6. A-02 / A-04 独立核对

### 6.1 A-04 降级路径（verify 步骤 5 日志 `.local-deps/.tmp-verify-degrade.log`，本轮重写时间戳 17:26）

```
-- [deps] 找到 Qt5 5.15.19
-- [deps] 未找到 libmpv，跳过播放器链接
-- [deps] Qt5   : LOCAL(.../.local-deps/root/usr)
-- [deps] libmpv: MISSING（pkg_check_modules mpv QUIET 未命中，进入 INTERFACE 降级）
-- [build] 缺少 Qt5 或 libmpv，跳过 GUI 可执行文件；纯逻辑库 xc_core 仍可构建
-- Configuring done (0.3s)
-- Generating done (1.1s)
```

`env -u CMAKE_PREFIX_PATH -u PKG_CONFIG_PATH -u CPLUS_INCLUDE_PATH -u LIBRARY_PATH` 屏蔽本地前缀后仍配置成功，`build/kylin/verify-degrade/tests/Makefile` 与 `lib/libxc_core.a` 均生成，`xc_core` 构建通过 → **A-04 降级路径 PASS**。

### 6.2 RUNPATH 三处源码（只读 grep，一字未改）

```
CMakeLists.txt:18:set(CMAKE_BUILD_RPATH "$ORIGIN/../lib")
CMakeLists.txt:19:set(CMAKE_INSTALL_RPATH "$ORIGIN/../lib")
cmake/Dependencies.cmake:85/86:set(CMAKE_BUILD_RPATH / CMAKE_INSTALL_RPATH "$ORIGIN/../lib")
cmake/Toolchain-x86_64.cmake:9/10:set(CMAKE_BUILD_RPATH / CMAKE_INSTALL_RPATH "$ORIGIN/../lib")
```

三处均为 `$ORIGIN/../lib` → **A-04 RUNPATH PASS**。

### 6.3 A-02 无 root 与跳过诚实性（命令 7）

- `run_core_tests.sh` 在 env 内无 root 执行成功（退出 0，见 §4）。
- `run_all_tests.sh` 在**未 source env** 的干净 shell 中：cmake 不在 PATH → 打印 `未找到 cmake，跳过目标环境构建与 CTest`，并 `未提供真实样本目录，跳过样本回归`，退出 0——缺失依赖时明确跳过、非静默失败，符合 A-02。
- 交付脚本静态扫描：6 个 `kylin-*.sh` 无 `sudo`/`apt install`/`dpkg -i`/`make install`/`cmake --install` → A-02 PASS（见 §3 第一行 PASS）。
- **观察项（非阻断）**：在 **source env 后**，`run_all_tests.sh` 第二步会找到本地 cmake 并执行**全量**构建，因 GUI API 不兼容而失败（退出 2、有明确编译错误，非静默）；该脚本未复用 `kylin-build.sh` 的 INTERFACE 降级。A-01 以 `run_core_tests.sh` 为准、降级由 `kylin-build.sh` 承担，故不影响硬性验收，但建议在适配说明中提示用户优先用 `kylin-build.sh`。详见 §8 问题清单 O-3。

---

## 7. A-05 / A-06 独立核对与诚实性审查

### 7.1 A-05 版本清单（`build/kylin/VersionManifest.txt`）

```
产品标识      : xinchuang-local-player
Qt5 版本      : 5.15.19
libmpv 版本   : 1.107.0
FFmpeg 版本   : 6.1.1-ok7k1.2
编译选项      :     --enable-gpl     --enable-shared
提交号        : v0.1-P0-MVP-baseline
提交号来源    : 默认基线标识（工作副本非 git 仓库）
GPL-only 选项 : OFF（必须为 OFF 方可打包）
RUNPATH       : $ORIGIN/../lib
```

五项字段齐全：Qt5 / libmpv / FFmpeg / 编译选项 / 提交号。取值核对：Qt5 5.15.19、libmpv 1.107.0 与 `pkg-config --modversion` 实测一致；FFmpeg 6.1.1 与系统 `ffmpeg -version` 一致；提交号 `v0.1-P0-MVP-baseline` 符合设计 §3.3 默认（工作副本非 git）。编译器 `GNU 12.3.0` 与实测本地 g++ 一致 → **A-05 PASS**。

> 说明：清单中 FFmpeg 编译选项含 `--enable-gpl` 是**如实摘录系统 ffmpeg 的 `-buildconf`**（`kylin-build.sh:31`，符合设计 §11.5「不伪造版本」）；本工程自身 `XC_ENABLE_GPL` 保持 OFF，授权边界为打包前阻断项（P2-01），不影响本轮构建/测试。

### 7.2 A-06 未验证清单诚实性（逐条审查 `KYLIN-ADAPTATION-NOTES.md`）

已验证 11 条 / 未验证 7 条，均未验证项逐条写明原因与 PRD 编号。**未发现把「跳过」写成「通过」**：
- GUI 构建、wid 嵌入/首帧/seek、真实样本、授权核对、.deb 实机、其他架构、XDG 运行时创建——全部落在「未验证清单」并标注 `PRD §5.2 / R-KL-P1-01 / R-KL-P0-03 / R-KL-P1-03 / R-KL-P2-01 / R-KL-P2-02 / §4.4`。
- 「已验证清单」中 R-KL-P0-03 标注为「入口装配**已静态核对**」而非「运行时通过」，XDG 目录创建另有独立 SKIP 行，措辞诚实 → **A-06 PASS**。
- 完整性微瑕：`PRD §5.2` 列举的未具备项含「**音画偏差**」，本清单未单列该词（被「无 GUI 实测条件」隐含覆盖）。属文档完整性细节，不改变「跳过未写成通过」的结论，记为观察项 O-1。

---

## 8. 降级验收正当性审视（本次 QA 重点）

结论：**GUI 未构建是客观依赖 API 不兼容所致，属正当降级，不是构建脚本写错或漏配**。证据链：

1. **真实报错**（`build/kylin/build-full.log` 与 `build/kylin/build-fallback.txt`）来自**黑名单源码** `src/player/MpvPlayer.cpp` 与 `src/ui/*`，是货真价实的 C++ 编译错误：
   ```
   MpvPlayer.cpp:72:36: error: 'MPV_EVENT_ERROR' was not declared in this scope
   MpvPlayer.cpp:119:62: error: invalid conversion from 'const void*' to 'void*' [-fpermissive]
   MpvPlayer.cpp:185:65: error: invalid conversion from 'const void*' to 'void*' [-fpermissive]
   PlayerControlBar.cpp:61:56: error: invalid use of incomplete type 'class QVariant'
   PlayerControlBar.cpp:83:42: error: cannot convert 'double' to 'const QVariant&'
   MainWindow.cpp:37:39: error: invalid use of incomplete type 'struct xc::core::Result<void>'
   ```
2. **根因是版本漂移**：PRD §6.1 / `kylin-deps.list` 期望 `libmpv-dev 0.32.0`，Kylin 源实际解包 **libmpv 1.107.0**（`.pc` `Version: 1.107.0`，适配说明亦记 1.107.0）。新版 mpv/Qt 头文件与基线源码 API 不匹配，正是 PRD §6.3 假设 B「若 ABI/API 不匹配，按降级验收处理并记录」预判的情形。
3. **处理方式合规**：`kylin-build.sh:59-83` 先尝试全量构建，失败后仅通过 CMake 开关 `-DXC_DISABLE_QT5=ON -DXC_DISABLE_MPV=ON` 回退到既有 INTERFACE 分支（设计 §3.2），**未修改任何黑名单源码**（§5 基线 62/62 佐证）；`build-fallback.txt` 真实记录原因。
4. **降级四条件全部满足**（PRD §5.2）：① A-01 257 断言全绿 ✓；② A-04 降级路径通过 ✓；③ GUI/嵌入/首帧/seek/音画/样本/.deb 等未具备项进入 A-06 ✓（音画偏差未单列，见 O-1）；④ A-03 环境脚本 + A-05 版本清单齐备 ✓。

---

## 9. A-01~A-06 逐条判定表（对应 PRD §5）

| 验收 | 标准（PRD §5） | 本轮实测 | 判定 |
|---|---|---|---|
| A-01 | 12 程序通过/失败 0；断言 257；`run_core_tests.sh` 退出 0 | 独立实测 12/0、257、退出 0；5× 稳定全绿 | **PASS** |
| A-02 | 两脚本无 root 可执行；缺依赖明确跳过非静默失败 | env 内/外实测；静态扫描 6 脚本无提权；缺 cmake/样本明确跳过 | **PASS**（观察项 O-3 非阻断） |
| A-03 | env 可复现、g++/cmake/pkg-config 解析到本地前缀、不写系统目录 | 自检三行 + `CMAKE_PREFIX_PATH` 前缀 + 静态扫描无系统写入 | **PASS** |
| A-04 | 齐备产 core/GUI；缺失产 core-tests；RUNPATH=`$ORIGIN/../lib` | 降级配置成功、core-tests 与 xc_core 产出；三处 RUNPATH 原样 | **PASS**（GUI 项见 §8 降级） |
| A-05 | 版本清单五项齐全且与实用版本一致 | Qt5/libmpv/FFmpeg/编译选项/提交号五项齐全、取值一致 | **PASS** |
| A-06 | 适配说明列已验证/未验证清单、未验证逐条写原因 | 11 已验证 / 7 未验证逐条带原因；无「跳过写成通过」 | **PASS**（完整性微瑕 O-1） |
| §5.2 | 降级验收四条件 | 四条件全部满足；GUI 未构建系客观 API 不兼容、非脚本 Bug | **降级成立** |

---

## 10. 问题清单（均无阻断、无需路由）

| 编号 | 问题 | 归属 | 证据 | 影响 |
|---|---|---|---|---|
| O-1 | A-06 未验证清单未单列「音画偏差」（被「无 GUI 实测条件」隐含覆盖） | Engineer（可选改进 `kylin-verify.sh`） | `KYLIN-ADAPTATION-NOTES.md` 未验证表 `grep 音画` = 0；PRD §5.2-3 列举该项 | 文档完整性细节；不改变验收结论 |
| O-2 | `tools/kylin-deps.list` 注释仍写「期望 libmpv-dev 0.32.0」，实际解包 1.107.0（正是降级根因） | Engineer（可选更新注释） | deps.list 注释 vs `mpv.pc Version: 1.107.0` vs 适配说明 1.107.0 | 注释漂移；适配说明已如实记录实际版本，非结论错误 |
| O-3 | source env 后 `run_all_tests.sh` 第二步全量构建因 GUI API 不兼容失败，脚本本身未复用 INTERFACE 降级 | Engineer（可选增强/文档提示） | §6.3 日志：退出 2、`PlayerControlBar.cpp` 编译错误 | A-01 以 `run_core_tests.sh` 为准、降级由 `kylin-build.sh` 承担；非硬性验收项 |

- **源码 Bug：0 个**；**脚本 Bug（阻断）：0 个**；**测试代码 Bug：0 个**。
- 三项均为可选优化/文档提示，不构成 FAIL，不触发返工。

---

## 11. 智能路由判定

**NoOne**。理由：
- 主验收 A-01~A-06 全部 PASS（含独立实测 12/257、5× 稳定、62 项基线、降级路径、RUNPATH、版本清单、诚实清单）。
- GUI 未构建属 PRD §5.2 **正当降级**（客观依赖 API 不兼容，非脚本 Bug，未改黑名单源码），四条件齐备。
- 无源码/脚本/测试 Bug；三项观察项为非阻断可选改进。
- 第 1 轮即全绿，无需第 2 轮回归。

---

## 12. 未验证项与原因（沿用适配说明，逐条）

| 验收编号 | 项 | 原因 |
|---|---|---|
| R-KL-P1-01 | GUI 可执行文件构建 | 本地 mpv 1.107.0 / Qt 5.15.19 头文件与基线源码 API 不兼容，CMake 回退 INTERFACE，未产出 GUI（PRD §5.2） |
| R-KL-P0-03 | mpv wid 窗口嵌入与首帧/seek 实测 | 无 GUI/样片实测条件，xcb 配置就位但未验证 XID 嵌入 |
| R-KL-P0-03 | XDG 缓存目录运行时创建 | `main.cpp` 的 `QDir().mkpath()` 已静态核对，GUI 未构建、入口未运行，未实测 |
| R-KL-P0-03 | 音画偏差 ≤1 帧实测（O-1 对应） | 无 GUI 运行与样片，隐含于「无 GUI 实测条件」 |
| R-KL-P1-03 | 真实样本冒烟回归 | 工作副本未提供授权样片，按 PRD 明确跳过 |
| R-KL-P2-01 | FFmpeg/libmpv 授权边界书面核对 | 打包前阻断项，本轮不处理授权文本 |
| R-KL-P2-02 | .deb 离线打包骨架实机验证 | 本轮仅配置级保留，未做系统级安装 |
| P2-其他架构 | ARM64 / LoongArch 实机验证 | 本轮仅 x86_64，toolchain 保持空占位（PRD §4.4） |

---

## 13. 交付物与边界声明

- 本报告：`docs/qa/QA-REPORT-KYLIN.md`（**未覆盖**原 `docs/qa/QA-REPORT.md`，后者在基线中且 62/62 校验一致）。
- verify 脚本自动重写 `build/kylin/verify-summary.txt`（26 行完整）与 `docs/kylin/KYLIN-ADAPTATION-NOTES.md`，属其正常行为，本轮已核验。
- QA **未修改任何业务源码**（`src/**`、`include/**`、`tests/**` 全程只读），仅新增本报告；未使用 sudo、未写系统目录、未使用 `rm`/`cp -a`。
