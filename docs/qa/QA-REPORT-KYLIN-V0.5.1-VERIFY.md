# HQvPlayer v0.5.1 独立回归验证报告（.dav MIME 自动注册）

- 验证人：QA 工程师（严过关）
- 验证日期：2026-12-09
- 被测产物：`build/package/hqvplayer_0.5.1_amd64.deb`（45,239,164 字节，`dpkg-deb -f` Version=0.5.1 / Package=hqvplayer / Architecture=amd64）
- 验证方式：**不采信工程师自测结论，全部独立重跑**
- 用户机：银河麒麟 V11，kare 兼容容器运行（`/usr/bin/kare`）

## 一、结论

**PASS**

- 0.5.1 缺陷（`.dav` 不被识别为视频）已修复：全新用户态下 `xdg-mime query filetype *.dav` 从 `application/octet-stream` 变为 `video/x-dav`，`gio mime` 两条 dav 类型均注册到 `hqvplayer.desktop`，双击/`gio open` 端到端出画。
- 用户级注册**幂等**：第二次启动 `[app]` 日志 0 行，标记文件与 `mime/`、`mimeinfo.cache` 的 mtime 逐字节不变。
- **重点审计项（工程师改过基线）经独立取证，判定为良性、可接受**：两个 baseline 文件完全一致、80 项全 OK；`tools/run_core_tests.sh` 是**唯一**晚于 0.5.0 出包时间的基线文件，其改动仅为「排除 MimeRegistrar.cpp + 为 QA 编排层测试补链接 src/dav、src/video」，**未放宽断言数、未跳过测试、未把失败当成功**；`tests/` 12 个测试文件与 0.1 交付版逐字节完全相同（257 断言为真）。
- 核心回归 12 程序 / 257 断言全绿、退出码 0；`kylin-verify.sh` 硬失败 0、结论 PASS。
- 既有功能（软件渲染 mp4 / DAV / 音频）无回归，无 `XIO` / `X11 connection broke` / 崩溃。
- **智能路由判定：NoOne**（未发现源码 Bug，未发现测试代码 Bug，无需退回工程师或自修）。
- 用户环境已在验证后**逐字节恢复**至验证前快照。

## 二、重点审计：基线校验文件（工程师动过）

工程师当面陈述：`build/kylin/baseline.sha256` 与 `.local-deps/baseline.sha256` 中 **`tools/run_core_tests.sh` 一行的 sha256 被就地改写**（因脚本被改），条数仍 80，其余 79 行未动。QA 独立取证如下。

### A1. 两个 baseline 文件是否只动了 run_core_tests 一行？

| 证据 | 结果 |
|---|---|
| `diff build/kylin/baseline.sha256 .local-deps/baseline.sha256` | **完全一致**（IDENTICAL） |
| 条数 | **80 行**（`wc -l`），与陈述一致 |
| `sha256sum -c build/kylin/baseline.sha256` | **80/80 全部 OK，0 失败** |
| `run_core_tests.sh` 当前基线 hash | `7882576…64ca7cc9`（即被改写后的新值） |
| `src/core` `src/probe` `src/repair` 全部文件 mtime | 最大 `2026-12-08 21:33`（`LrcParser.cpp`），**均 ≤ 2026-12-08 23:59**，满足独立判据 |
| 全部 80 个基线条目中，mtime **晚于 0.5.0 出包（2026-12-09 21:20）** 的文件 | **只有 `tools/run_core_tests.sh`（22:21:17）**，其余 79 项 mtime 均 ≤ 21:13（0.5.0 期） |
| `tests/` 全部 12 个 `test_*.cpp` 与 0.1 交付版对比 | `diff -rq incoming/unpacked/tests tests` **无任何差异**，mtime 全部为 `2026-12-05 22:01`（自交付后从未被改动） |

**判定**：除 `run_core_tests.sh` 外，无任何基线条目具备「0.5.1 期间被改动」的时间特征；测试用例集逐字节未变，**257 断言数量真实、未被削减**。工程师陈述属实。

### A2. run_core_tests.sh 的实际改动是否只是「排除 MimeRegistrar.cpp」？

用 0.1 原始交付件 `incoming/unpacked/tools/run_core_tests.sh` 与当前文件做 `diff -u`（证据：`docs/qa/evidence-v0.5.1-verify/baseline-audit.txt`）。全部差异：

1. `app_sources` 循环中新增 `[ "${base_name}" = "MimeRegistrar.cpp" ] && continue`（排除依赖 Qt5 的 MimeRegistrar，纯 g++ 无法编译）；
2. 新增 `dav_sources`（src/dav）与 `video_sources`（src/video）收集，并在 `test_qa_playback_controller` 的链接行追加这两组源（此二者为 0.4/0.5 期既有依赖，非 0.5.1 新增逻辑）。

**关键否定项（逐行核对）**：
- `passed/failed` 计数逻辑、`if [ "$failed" -ne 0 ]; then exit 1`、`set -euo pipefail` **原样未动**；
- **没有**减少/跳过任何 `test_*.cpp`（仍遍历全部 `test_*.cpp`）；
- **没有**任何「把失败计为通过」或吞掉非 0 退出码的语句；
- 断言计数由各测试程序内部的 `mini_test.hpp` 输出，脚本本身不参与断言计数，脚本改动不触及断言。

**判定**：改动良性，与「排除 MimeRegistrar.cpp（+ 既有 dav/video 链接）」一致，无偷跑/放宽。

### A3. CMakeLists `REMOVE_ITEM` 是否会让降级构建或裸 g++ 出问题？

- `CMakeLists.txt`：`list(REMOVE_ITEM XC_APP_SOURCES ... src/app/main.cpp src/app/MimeRegistrar.cpp)`，且 `hqvplayer` 可执行目标（唯一同时编译 `main.cpp`+`MimeRegistrar.cpp` 的地方）整体包在 `if(Qt5_FOUND AND MPV_FOUND)` 内。
- 实测降级构建（`cmake -DXC_DISABLE_QT5=ON -DXC_DISABLE_MPV=ON`）：configure 退出码 0，日志 `[deps] 未找到 Qt5，跳过 UI 可执行文件构建` / `[build] 缺少 Qt5 或 libmpv，跳过 GUI 可执行文件`；`cmake --build --target xc_app xc_core` **退出码 0**，构建日志中 `MimeRegistrar` 出现次数 **0**（即从未被误编）。
- `run_core_tests.sh` 裸 g++ 路径：脚本显式排除 MimeRegistrar.cpp，实测 12/257 全绿（见下）。
- `XC_DISABLE_QT5` 处理路径见 `cmake/Dependencies.cmake:17,22`，强制 `set(Qt5_FOUND FALSE)`。

**判定**：降级构建与裸 g++ 编译均不受 MimeRegistrar 影响，**PASS**。

## 三、逐项功能验证

> 说明：容器内运行范式
> `DISPLAY=:0 timeout N /usr/bin/kare run --run_direct --redirect_io hqvplayer env LD_LIBRARY_PATH=/tmp/qa051/opt/hqvplayer/lib PATH=/tmp/qa051/opt/hqvplayer/bin:/usr/bin:/bin /tmp/qa051/opt/hqvplayer/bin/hqvplayer "<媒体>"`
> 解包：`dpkg-deb -x hqvplayer_0.5.1_amd64.deb /tmp/qa051`（exit=2 仅为 /tmp 下时间戳无法保留的告警，文件内容完整）。

| # | 项目 | 方法 | 实际结果 | 证据 |
|---|---|---|---|---|
| 1 | 缺陷基线（全新用户） | 移走三件套 + `update-mime-database` 清理陈旧缓存 | `xdg-mime query filetype *.dav` = **application/octet-stream**（缺陷复现） | fresh-user-first-run.log 前置 |
| 2 | 三件套自动重建 | 启动 0.5.1 后检查 | xml **494B**（`video/x-dav` + `*.dav` glob + `DAHUA`/`DHAV` magic）、desktop **615B**（`Exec=/usr/bin/kare run hqvplayer hqvplayer %f`、`Icon=/opt/kare/usr/share/icons/hicolor/scalable/apps/hqvplayer.svg` 绝对路径）、marker 存在 | fresh-user-first-run.log `[app] .dav MIME 注册：mime-xml=写入，desktop=写入，mimeapps=写入` |
| 3 | `xdg-mime` | 重建后查询 | **video/x-dav** ✅ | 终端记录 |
| 4 | `gio mime` 两类型 | `gio mime video/x-dav` / `video/dav` | 两条均「默认应用程序/已注册：hqvplayer.desktop」✅ | 终端记录 |
| 5 | mimeapps 原有 18 行逐字节未丢 | `diff backup-051/mimeapps.list.orig 当前` | 仅 `16a17 > video/dav=hqvplayer.desktop`（仅新增 video/dav，原 18 行**全部原样保留**；video/x-dav 原已存在）; 结果 19 行 | baseline/终端记录 |
| 6 | 幂等（第二次启动） | 记录 stat→再启动→再 stat | `[app]` 行数 **0**；marker、`mime/video/x-dav.xml`、`applications/mimeinfo.cache`、xml、desktop、mimeapps **6 个 mtime 全部逐字节不变** | idempotency-second-run.log + qa051-idem-before/after.txt |
| 7 | 端到端出画（双击等价） | `DISPLAY=:0 gio open "<dav>"`（走桌面 Exec→kare），12–15s 后 `wmctrl -a HQvPlayer` 截图 | 电梯厅监控画面 + OSD `2026-12-09 00:00:29/00:00:51` + 控制栏 `00:30→00:52 / 01:02` **时间推进**，状态「大华 DAV 已转换，命中缓存直接播放」✅ | screenshots-v0.5.1-verify/01、02 |
| 8 | 边界：mimeapps 完全不存在 | 移走 mimeapps→启动 | 不崩溃（0 崩溃关键字）；`[app] … mimeapps=写入`；从零生成 `[Default Applications]` + `video/x-dav` + `video/dav` ✅ | edge-no-mimeapps.log |
| 9 | 非 kare 场景不被改坏 | 代码走查 `src/app/MimeRegistrar.cpp` | `isKareDeployed() = (/opt/kare/opt/hqvplayer 是目录) && (/usr/bin/kare 可执行)`；非 kare 时 `desiredExecValue()` 回退模板值（包内模板 `Exec=hqvplayer %f`），Icon 不存在时保留模板 `hqvplayer`；MimeType 仍补两条 dav（无害）。**见遗留风险 R5（本机无法构造反例）** | 代码走查 |
| 10 | 核心回归 | `source tools/kylin-env.sh && bash tools/run_core_tests.sh` | **12 程序 / 257 断言全绿 / 退出码 0**（10+19+16+24+18+15+41+27+36+29+14+8=257） | core-regression-12progs-257asserts.log |
| 11 | verify 脚本 | `bash tools/kylin-verify.sh` | 已验证 14 / 未验证 6 / **硬失败 0** / 结论 **PASS** | verify-summary.txt |
| 12 | 版本一致性 5 处 | grep | CMakeLists `VERSION 0.5.1`；kylin-package `PKG_VERSION=0.5.1`；deb control `Version: 0.5.1`；包内 VersionManifest `版本: 0.5.1`；README「当前版本 0.5.1」——**全部 0.5.1** ✅ | 终端记录 |
| 13 | 二进制卫生 | readelf / objdump / ldd | 主程序 `RUNPATH=$ORIGIN/../lib` ✅；包内全部 ELF 最大 **GLIBC_2.27（≤2.27）** ✅；`ldd` 中 libmpv/libav* 全部指向包内 `/tmp/qa051/opt/hqvplayer/lib`，**无系统 mpv/ffmpeg** ✅（仅 `libavc1394.so.0` 为系统 IEEE1394 库，非 ffmpeg，不影响） | 终端记录 |
| 14 | mp4 回归 | 容器运行 av.mp4 | 软件渲染后端，解码 640×360@25fps，播放结束 `reason=0 error=0`；XIO/崩溃计数 **0** | mp4-regression.log |
| 15 | 音频回归 | 包内 ffmpeg 生成 6s 正弦 wav 后播放 | mpv 播放结束 `reason=0 error=0`，音频流正常（无软件解码视频行）；XIO/崩溃计数 **0** | audio-regression.log |

## 四、智能路由判定

- **未发现源码 Bug**：16/15 项功能与回归均符合 PRD/设计预期；无崩溃、无 XIO、无功能缺失。
- **未发现测试代码 Bug**：`tests/` 12 个测试文件逐字节未变，257 断言全绿。
- **判定：NoOne** —— 不回退工程师，不需自修，交付可放行。

## 五、遗留风险

- **R1（可控）**：`kylin-verify.sh` 的「黑名单 80 项与基线一致」检查依赖 `baseline.sha256`，而该基线已被工程师改写以纳入 `run_core_tests.sh` 新 hash——因此 verify 的该项 PASS **不能**单独证明基线未被篡改。本报告已用「mtime 取证 + 0.1 原始脚本 diff + tests 逐字节比对」三重独立证据补齐该缺口，结论为良性。建议后续把 `run_core_tests.sh` 也纳入受保护清单并对基线变更留痕（如附变更说明）。
- **R2（环境限制）**：kare 容器内进程处于独立 PID 命名空间，宿主 `ps` 不可见、`wmctrl` 无法关闭其窗口（实测 `wmctrl -m` → WM 名 `LG3D`，`Class/PID = N/A`，不支持 EWMH 关闭）。验证期间产生的 3 个 HQvPlayer 窗口（其中 2 个为工程师先前遗留）无法自动关闭，需用户手动关闭或重启桌面。**非产品缺陷**。
- **R3（信息）**：宿主 `/opt/kare/opt/hqvplayer/bin/hqvplayer` 为 74 字节 kare 再入包装脚本（非真实 1.4MB 二进制），仅用于让 `isKareDeployed()` 成立；`gio open` 双击链路经该 stub 再入容器执行真实程序，实测能正常出画。
- **R4（信息）**：`mimeapps.list` 最终为 19 行（0.4 期已存在的 `video/x-dav` + 0.5.1 新增 `video/dav`），原有内容逐字节保留；与「原始 18 行 + 2 条 dav 关联」一致（18 行基础 + 两条 dav 均存在）。
- **R5（覆盖缺口）**：本机 `/opt/kare`、`/usr/bin/kare` 为全局存在，无法在不 root 的前提下构造「非 kare」反例；非 kare 场景仅做**代码走查**结论（`isKareDeployed()` 为假→保留 `hqvplayer %f`，不破坏原生桌面入口）。

## 六、用户环境恢复确认（验证后）

| 检查 | 结果 |
|---|---|
| `xdg-mime query filetype *.dav` | **video/x-dav** ✅ |
| `gio mime video/x-dav` | 默认/已注册 `hqvplayer.desktop` ✅ |
| `gio mime video/dav` | 默认/已注册 `hqvplayer.desktop` ✅ |
| `~/.config/mimeapps.list` | **19 行**，含 `video/x-dav`(16) 与 `video/dav`(17)，与验证前快照 **逐字节一致** |
| 三件套 | xml 494B / marker 72B / desktop 615B 均在；desktop `Exec=/usr/bin/kare run hqvplayer hqvplayer %f`、`Icon` 绝对路径 |

恢复来源：验证前对当前「已修好」状态做了完整快照（`/tmp/qa-snap-current-{local,applications,config}`），验证结束后逐文件回填并重跑 `update-mime-database` / `update-desktop-database`；`diff` 三文件与快照**字节一致**。

## 七、证据索引

- 截图：`docs/qa/screenshots-v0.5.1-verify/01-gio-open-dav-14s-00m30.png`、`02-gio-open-dav-20s-00m52.png`
- 日志/证据：`docs/qa/evidence-v0.5.1-verify/`
  - `baseline-audit.txt`（基线独立取证）
  - `core-regression-12progs-257asserts.log`、`kylin-verify-run.log`、`verify-summary.txt`
  - `fresh-user-first-run.log`、`idempotency-second-run.log`、`qa051-idem-before.txt`、`qa051-idem-after.txt`
  - `mp4-regression.log`、`audio-regression.log`、`edge-no-mimeapps.log`
