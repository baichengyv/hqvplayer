# QA 独立复核报告：HQvPlayer 0.2.4 银河麒麟 V10 SP1 兼容修复

> 本报告由 QA（严过关）**独立重跑**关键检查后撰写，不引用工程师报告中的通过结论作为证据。
> 被复核对象：`build/package/hqvplayer_0.2.4_amd64.deb`（44,795,028 字节，2026-12-08 20:22）
> 复核日期：2026-12-08　|　项目根：`xinchuang-local-player`　|　未执行任何 commit / push

---

## 0. 总览与路由判定

| # | 验证项 | 独立实测结果 | 判定 |
|---|---|---|---|
| 1 | 核心回归（V11 工具链） | 12 程序 / 257 断言 / 0 失败 | ✅ 通过 |
| 1b | 核心回归（bionic GCC 7.3 工具链） | 12 程序 / 257 断言 / 0 失败；12 个二进制最高 GLIBC_2.14 | ✅ 通过 |
| 1c | glibc 2.27 真实加载器跑 12 个测试二进制 | 12/12 rc=0 | ✅ 通过 |
| 2 | 全包 ELF 的 GLIBC 符号上限 | 104 个 ELF，最高 **GLIBC_2.27**；objdump -T 与 readelf --version-info 逐项一致 | ✅ 通过 |
| 3 | 动态库闭包（`ldd`） | 104/104 动态 ELF，`not found` **0** | ✅ 通过 |
| 4 | 黑名单零改动 | `git diff HEAD -- …` 输出 **0 字节** | ✅ 通过 |
| 5 | 版本一致性 / RUNPATH | 5 处均为 0.2.4；RUNPATH 三处均为 `$ORIGIN/../lib` | ✅ 通过 |
| 6 | 启动冒烟 | V11 offscreen/minimal、glibc 2.27 loader + minimal 均 exit 124（持续进事件循环），无崩溃/符号错误 | ✅ 通过 |
| 7 | 第三方降级影响 | Qt 5.9.5 / libmpv 0.27.2 / FFmpeg 3.4.2；H.264/HEVC/VP9 解码+seek 冒烟通过；**AV1 解码缺失**（PRD 定为 P2「不承诺」） | ⚠️ 通过（有残留风险） |
| 8 | 基线陈旧说法 | 属实：基线 mtime 12-07 19:45:45，内容对应 d8f3e71/467bed6（早于 f73970d 22:32:24）；4 个文件相对 HEAD 零改动 | ✅ 属实，不阻塞 |

**智能路由判定：`NoOne`**

- 8 项指定检查全部通过；未发现需要 Engineer 修复的源码缺陷，也未发现需要 QA 自修的测试断言错误。
- 复核过程中新发现 2 项**非阻塞**问题（见 §9），其中"授权文案与实际 FFmpeg 编译选项不符"属于合规文案风险，已升级给 team-lead 决策，**不在本次 QA 自修范围内**（改动会触及 build 脚本并需重打包，超出 QA 权限）。
- 复核脚本本身有 1 次 QA 侧操作错误（process substitution / LD_LIBRARY_PATH 污染），已由 QA 当场自行纠正，不计入源码 bug。

---

## 1. 核心回归（权威入口 `tools/run_core_tests.sh`）

### 1.1 V11 工具链（本机 g++ 12）

命令：`source tools/kylin-env.sh && bash tools/run_core_tests.sh`

```
[env] g++ -> .local-deps/root/usr/bin/g++ (12)
[env] pkg-config Qt5Widgets -> 5.15.19 / mpv -> 1.107.0
[test_file_fingerprint]     断言通过 10，失败 0
[test_lru_proxy_cache]      断言通过 19，失败 0
[test_media_profile]        断言通过 16，失败 0
[test_profile_rules]        断言通过 24，失败 0
[test_progress_mapper]      断言通过 18，失败 0
[test_qa_file_fingerprint]  断言通过 15，失败 0
[test_qa_lru_proxy_cache]   断言通过 41，失败 0
[test_qa_playback_controller] 断言通过 27，失败 0   （[app] 后台重封装失败：模拟重封装失败 — 预期桩日志）
[test_qa_profile_rules]     断言通过 36，失败 0
[test_qa_progress_mapper]   断言通过 29，失败 0
[test_qa_repair_policy]     断言通过 14，失败 0
[test_repair_policy]        断言通过 8，失败 0
[run_core_tests] 测试程序通过 12 个，失败 0 个     EXIT=0
```

断言求和：10+19+16+24+18+15+41+27+36+29+14+8 = **257**。

### 1.2 bionic GCC 7.3 工具链

命令：
```bash
export COMPILER_LIBS=<root>/.local-deps/compat227/compiler-libs
export HOST_USR=<root>/.local-deps/root/usr
export LD_LIBRARY_PATH="$COMPILER_LIBS:$HOST_USR/lib/x86_64-linux-gnu:$HOST_USR/lib"
export CXX=<root>/.local-deps/compat227/cxx227
bash tools/run_core_tests.sh
```

结果：12 程序 / 257 断言 / 0 失败，`EXIT=0`，与 V11 工具链逐项一致。

> 说明：首次直接调用 `cxx227` 时因未设 `LD_LIBRARY_PATH` 导致 `cc1plus: libisl.so.19: cannot open shared object file`，12 个程序全部编译失败。按 `tools/compat227-build.sh:36` 的隔离口径补上 `compiler-libs` 后通过。这是**测试调用环境**问题，非源码缺陷。

12 个新编译二进制的 `objdump -T` 最高版本全部为 **GLIBC_2.14**（不是 2.34；2.34 是首次失败后残留的 V11 旧二进制）。

### 1.3 glibc 2.27 真实加载器

```
$COMPAT/lib/x86_64-linux-gnu/ld-2.27.so --library-path <bionic libs> <test_binary>
PASS test_file_fingerprint ... 10 断言
... （12/12 全部 rc=0）
=== loader results: pass=12 fail=0 ===
```

---

## 2. GLIBC 符号上限（全包 104 个 ELF）

脚本：遍历 `build/package/hqvplayer_0.2.4_amd64/opt/hqvplayer` 全部文件 → `file -b` 筛出 ELF → 对同一文件分别用 `objdump -T` 与 `readelf --version-info` 提取 `GLIBC_x.y`，取 `sort -V | tail -1`。

```
ELF_COUNT=104
=== objdump -T 分布 ===
  8  2.2
  4  2.4
 73  2.14
  2  2.15
  1  2.16
  6  2.17
 10  2.27        ← 上限
=== readelf --version-info 分布 ===  （与上面完全一致）
  8  2.2 / 4  2.4 / 73  2.14 / 2  2.15 / 1  2.16 / 6  2.17 / 10  2.27
=== 违规项（>2.27 或两种工具不一致）===  （空）
```

点名文件：

| 文件 | 最高 GLIBC | 备注 |
|---|---|---|
| `bin/hqvplayer` | **2.14** | 主程序 |
| `lib/libmpv.so.1`（= `libmpv.so.1.25.0`） | **2.27** | 包内上限之一 |
| `lib/libQt5Core.so.5`（= `.5.9.5`） | **2.17** | |
| `lib/libavcodec.so.57`（= `.57.107.100`） | **2.27** | **注意：包内是 `.57`，不是 `.58/.60`** |
| `lib/libavformat.so.57` / `libavfilter.so.6` | **2.27** | |
| `lib/platforms/libqxcb.so` | **2.2** | |

达到 2.27 的 10 个 ELF：`libmpv.so.1`、`libmpv.so`、`libmpv.so.1.25.0`、`libavcodec.so.57`、`libavcodec.so.57.107.100`、`libavformat.so.57`、`libavformat.so.57.83.100`、`libavfilter.so.6`、`libavfilter.so.6.107.100`、`libcdio.so.17`。

**结论：全包上限 GLIBC_2.27，无超限项。** 与 0.2.3（主程序含 `__isoc23_sscanf@GLIBC_2.38`）相比，根因已消除。

---

## 3. 动态库闭包

命令：对 `/tmp/qa_elf_list.txt` 中 104 个 ELF 逐个执行
`LD_LIBRARY_PATH=<pkg>/lib:<pkg>/lib/platforms ldd <elf>`

```
ELF_TOTAL=104  DYNAMIC=104  STATIC=0
ELFS_WITH_NOT_FOUND=0
all 'not found' lines: (none)
unique unresolved names: (empty)
```

**注意（重要限定）**：该 0 缺失是在 **V11 主机**上取得的。有约 40 个非 glibc 基础库由宿主系统提供而非随包分发，例如 `libX11.so.6`、`libasound.so.2`、`libsmbclient.so.0`、`libwayland-client.so.0`、`libGL.so.1`、`libass.so.9`、`libdvdnav.so.4`、`libpulse.so.0`、`libdrm.so.2` 等；`libmpv.so.1` 的 `DT_NEEDED` 含 `libsmbclient.so.0`。`DEBIAN/control` 的 `Depends` 仅声明 `libc6, libstdc++6`。这些库在 V10 SP1 桌面版上应存在且版本兼容，但**本环境无法证明**。详见 §9。

---

## 4. 黑名单零改动

```
$ git diff HEAD -- src/core src/probe src/repair src/player src/ui \
      src/app/PlaybackController.cpp tests include | wc -c
0
$ git diff HEAD --stat -- <同上>    →  空
$ git diff HEAD --name-only
CMakeLists.txt
README.md
cmake/Dependencies.cmake
tools/kylin-common.sh
tools/kylin-package.sh
```

工作区另有未跟踪新增：`tools/compat227-bootstrap.sh`、`tools/compat227-build.sh`、`tools/compat227-patch-qt.sh`、`docs/qa/QA-REPORT-KYLIN-V0.2.4-COMPAT.md`。均在黑名单之外。

**结论：零改动成立。**

---

## 5. 版本一致性与 RUNPATH

| 位置 | 实测值 |
|---|---|
| `CMakeLists.txt:2` | `project(xinchuang_local_player VERSION 0.2.4 LANGUAGES CXX)` |
| `tools/kylin-package.sh:17` | `PKG_VERSION="0.2.4"` |
| `README.md:56` | `sudo dpkg -i hqvplayer_0.2.4_amd64.deb` |
| deb `DEBIAN/control` | `Version: 0.2.4` |
| 包内 `share/VersionManifest.txt` | `版本 : 0.2.4` |
| Manifest 其他字段 | 编译器 GNU 7.3.0 / Qt 5.9.5 / libmpv 1.25.0 / FFmpeg 7:3.4.2-2 / 提交号 d1d7e63 / GPL-only OFF / RUNPATH `$ORIGIN/../lib` |

RUNPATH 三处配置：
- `CMakeLists.txt:18-19` → `set(CMAKE_BUILD_RPATH "$ORIGIN/../lib")` / `set(CMAKE_INSTALL_RPATH "$ORIGIN/../lib")`
- `cmake/Dependencies.cmake:86-87` → 同上
- `cmake/Toolchain-x86_64.cmake:9-10` → 同上

打包后主程序 `readelf -d`：`(RUNPATH) Library runpath: [$ORIGIN/../lib:]`（尾随冒号为 0.2.3 起既有现象，见 §9.3）。

deb 载荷校验：`dpkg-deb -c | grep '^-'` = 109 个文件；解包目录去掉 `DEBIAN/control`、`DEBIAN/postinst` 后 = 109 个文件，一致。

---

## 6. 启动冒烟

统一设置：`XC_SKIP_DEFAULT_PROMPT=1`，`QT_PLUGIN_PATH=<pkg>/lib`，`QT_QPA_PLATFORM_PLUGIN_PATH=<pkg>/lib/platforms`。

| 场景 | 命令要点 | exit | 日志 |
|---|---|---|---|
| V11 本机 offscreen | `<pkg>/bin/hqvplayer`, `QT_QPA_PLATFORM=offscreen` | **124**（8s timeout） | 仅重复 `QObject::startTimer: Timers can only be used with threads started with QThread`；无崩溃/符号错误 |
| V11 本机 minimal | 同上，`QT_QPA_PLATFORM=minimal` | **124** | 同上 |
| glibc 2.27 真实加载器 + minimal | `ld-2.27.so --library-path <bionic 全部 .so 目录>:<pkg>/lib:<pkg>/lib/platforms <pkg>/bin/hqvplayer` | **124** | 日志为空；`grep -iE 'symbol lookup\|version .* not found\|undefined symbol\|cannot open shared\|segmentation\|Aborted' → (none)` |

exit 124 表示进程持续存活至超时，即已越过动态链接阶段并进入 Qt 事件循环，属预期。

> 复核中曾出现一次 `libmsrpc3.so.0: cannot open shared object file`。定位后确认该文件存在于 `.local-deps/compat227/root/usr/lib/x86_64-linux-gnu/samba/libmsrpc3.so.0`，是**我的 `--library-path` 未包含 samba 子目录**所致，补入 bionic 根下全部含 `.so` 的目录后即通过；非包内缺陷。

---

## 7. 第三方降级影响评估

### 7.1 包内实际版本（独立取证）

| 组件 | 0.2.3 | 0.2.4 包内实测 | 取证方式 |
|---|---|---|---|
| Qt5 | 5.15.19 | **5.9.5** | `strings libQt5Core.so.5.9.5 \| grep -m3 '^5\.9\.'` → `5.9.5` |
| libmpv | 1.107.0（mpv 0.37） | **0.27.2**（SO 名 `libmpv.so.1.25.0`） | `strings libmpv.so.1.25.0 \| grep '^mpv '` → `mpv 0.27.2` |
| FFmpeg | 6.1.1-ok7k1.2 | **3.4.2-2**（`libavcodec.so.57.107.100`） | 包内 `ffmpeg -version`，`libavcodec 57.107.100 / libavformat 57.83.100` |

### 7.2 解码能力实测（包内 ffmpeg 3.4.2）

`-decoders` 输出：`h264` ✅、`hevc` ✅、`vp9` ✅（含 `libvpx-vp9`）、**`av1` ❌ 无任何 av1 解码器**。
对照 0.2.3 的 ffmpeg 6.1.1：存在 `libdav1d`、`libaom-av1`、`av1`、`av1_cuvid`、`av1_qsv` 五种 AV1 解码器 → **AV1 能力确为回归**。

但 PRD-MVP.md:70 将 AV1 列为 **R-P2-02**，描述为"FFmpeg 支持但低配机解码代价高，不承诺"；格式覆盖矩阵亦标 P2「待验证」。因此**不构成发布阻塞**，属于需写入发布说明的能力退化。

### 7.3 合成样片冒烟（包内 ffmpeg / ffprobe）

环境内没有真实视频样片（找到的 `*.source.mp4` 均为 33 字节占位文件，`moov atom not found`）。改用包内 ffmpeg 3.4.2 的 lavfi 生成 320×240 / 3s / 10fps 合成片：

```
GEN_OK h264 enc=libx264 size=46016
GEN_OK hevc enc=libx265 size=15742
GEN_OK vp9  enc=libvpx-vp9 size=23582

test_h264.mp4  probe=h264,320,240  decode=OK  seek=OK
test_hevc.mp4  probe=hevc,320,240  decode=OK  seek=OK
test_vp9.mp4   probe=vp9,320,240   decode=OK  seek=OK
```

seek 项为 `-ss 1.5 -t 1 -f null -`，无 stderr。

### 7.4 倍速 / seek API 兼容性

`src/player/MpvPlayer.cpp` 使用的 `mpv_set_property("speed", MPV_FORMAT_DOUBLE)`、`mpv_set_property_string("pause")`、命令 `seek <pos> <mode>`、属性 `time-pos` / `duration` 均属 mpv 0.27 已支持的稳定 API，构建与 257 断言回归通过。源码中"mpv 1.107"字样的注释为陈旧注释，不影响 ABI。

**明确标注：未做真机播放验证。** 本机无 V10 SP1 桌面环境、无真实用户样片；上述仅为工具链级解码/seek 冒烟，不覆盖 GUI 首帧、音画同步、倍速听感、4K H.265 负载。

---

## 8. 基线陈旧说法核实

**基线文件**：`build/kylin/baseline.sha256`，大小 6153 字节。

```
修改时间：2026-12-07 19:45:45.700596739 +0800
创建时间：2026-12-05 22:11:00.679547388 +0800
```

`git log --date=iso` 关键提交：

```
d8f3e71 2026-12-07 19:45:50 +0800 fix: 补齐灰蓝皮肤 hover 态色值 #9dc0ec
467bed6 2026-12-07 19:50:38 +0800 docs(qa): 更新修复提交 hash ...
2c73fd8 2026-12-07 22:02:51 +0800 feat: v0.2.0 列表收放/全盘浏览/...
f73970d 2026-12-07 22:32:24 +0800 fix: v0.2.2 全屏时隐藏底部状态栏
d1d7e63 2026-12-07 23:10:00 +0800 fix: v0.2.3 打包自包含解码链
```

逐项比对当前工作区与基线，恰有 4 项不一致：

| 文件 | 基线 sha256 | 当前 sha256 | 与 HEAD 比对 |
|---|---|---|---|
| `include/xinchuang/ui/MainWindow.hpp` | `fb4f0681…62968caa` | `9c3b6955…93fc3ad266` | IDENTICAL |
| `include/xinchuang/ui/PlayerControlBar.hpp` | `5a128acf…271899234` | `e98b8a69…dff32` | IDENTICAL |
| `src/ui/MainWindow.cpp` | `710ac5e4…c4586` | `5cc53942…5169e` | IDENTICAL |
| `src/ui/PlayerControlBar.cpp` | `af7aa122…7899234` | `59459654…fc5169e` | IDENTICAL |

进一步做 hash 溯源：这 4 个文件的基线哈希分别能在 `c93d02c`、`d8f3e71`、`8a0c538`、`467bed6` 的对应 blob 中命中；在 `2c73fd8`（v0.2.0）之后的所有提交中均不再命中。

**结论：工程师的说法属实，且比其描述更早——基线内容实际对应 v0.2.0 之前的状态（最晚 467bed6，19:50:38），而不仅早于 f73970d。4 项差异来自 v0.2.0 的正常 UI 功能迭代，与本次 0.2.4 兼容修复无关。不阻塞发布。**

建议（非阻塞）：单独安排一次基线重建，否则 `tools/kylin-verify.sh` 的 `verify_baseline` 步骤会持续产生 4 条假阳性。本次未擅自改写基线文件——它是"改动前基线"，重建应作为独立变更评审。

---

## 9. 新发现（工程师报告未覆盖）

### 9.1 ⚠️ 授权文案与实际 FFmpeg 编译选项不符（合规文案，需 team-lead 决策）

包内 `VersionManifest.txt` 写：

```
FFmpeg 版本   : 7:3.4.2-2
编译选项      : Ubuntu 18.04 bionic 预编译包（LGPL 构建）
GPL-only 选项 : OFF（必须为 OFF 方可打包）
```

但包内 `ffmpeg -version` 第三行实测包含：

```
configuration: ... --enable-gpl --disable-stripping --enable-avresample ...
               --enable-libx264 --enable-libx265 ... --enable-shared
```

即随包 FFmpeg 3.4.2 是 **GPL 构建**（含 x264/x265）。`XC_ENABLE_GPL=OFF` 只约束 app 自身 CMake 选项（`cmake/Packaging.cmake:12`），并不改变随包预编译库的实际许可。文案"LGPL 构建"与事实不符。

补充：0.2.3 随包 FFmpeg 6.1.1 同样带 `--enable-gpl`，因此这是**沿袭的合规文案缺口**，不是本次修复新引入的运行时缺陷；但 0.2.4 的"LGPL 构建"是新增的具体断言。建议发布前由 team-lead/法务决定是否修正 `tools/compat227-build.sh:60` 的 `ffmpeg_config` 文案并重新生成 manifest，**QA 未擅自修改**。

### 9.2 ⚠️ 包并非完全自包含（残留部署风险）

`DEBIAN/control` 声明 `Depends: libc6, libstdc++6`，但 `ldd` 显示运行时还从宿主系统解析约 40 个库（§3 列表）。其中 `libsmbclient.so.0` 由 V11 宿主 `/lib/x86_64-linux-gnu/` 提供，bionic 版本位于 `usr/lib/x86_64-linux-gnu/samba/` 私有目录且未打包。V10 SP1 上若这些库版本不同或缺失，动态链接会失败。本环境无法验证，建议 V10 真机安装后先跑 `ldd <pkg>/bin/hqvplayer | grep 'not found'`。

### 9.3 ℹ️ RUNPATH 尾随冒号（既有低危）

打包后 `(RUNPATH) [$ORIGIN/../lib:]` 末尾多一个空路径元素；0.2.3 包同样如此。非本次引入，低危，记录备查。

### 9.4 ℹ️ 启动期重复 Qt 定时器告警

V11 offscreen/minimal 启动日志重复出现 `QObject::startTimer: Timers can only be used with threads started with QThread`，但进程持续存活至超时，glibc 2.27 loader 路径下日志为空。属于告警而非失败，未升级为缺陷。

---

## 10. 复核用命令（可复现）

```bash
cd <root>
source tools/kylin-env.sh && bash tools/run_core_tests.sh          # V11 12/257

# bionic 工具链
export COMPILER_LIBS=<root>/.local-deps/compat227/compiler-libs
export HOST_USR=<root>/.local-deps/root/usr
export LD_LIBRARY_PATH="$COMPILER_LIBS:$HOST_USR/lib/x86_64-linux-gnu:$HOST_USR/lib"
export CXX=<root>/.local-deps/compat227/cxx227
bash tools/run_core_tests.sh                                       # bionic 12/257

# GLIBC 上限：对 104 个 ELF
objdump -T "$elf" | grep -oE 'GLIBC_[0-9]+\.[0-9]+' | sort -V | tail -1
readelf --version-info "$elf" | grep -oE 'GLIBC_[0-9]+\.[0-9]+' | sort -V | tail -1

# 闭包
LD_LIBRARY_PATH=<pkg>/lib:<pkg>/lib/platforms ldd "$elf" | grep 'not found'

# 黑名单
git diff HEAD -- src/core src/probe src/repair src/player src/ui \
    src/app/PlaybackController.cpp tests include

# glibc 2.27 启动
timeout 8 env LD_LIBRARY_PATH="$LP" QT_QPA_PLATFORM=minimal \
    <compat>/lib/x86_64-linux-gnu/ld-2.27.so --library-path "$LP" \
    <pkg>/bin/hqvplayer
```

---

## 11. 最终判定

- **功能与兼容性**：通过。0.2.4 包已消除 V10 SP1 的 glibc 高版本符号根因，核心回归双工具链全绿，闭包/黑名单/版本/启动四项均符合预期。
- **路由**：**NoOne**（无源码 bug、无需 QA 自修测试）。
- **发布前置建议（非阻塞，需 team-lead 决策）**：① 修正/确认 §9.1 的 LGPL 文案；② 在发布说明中注明 AV1 解码能力随 FFmpeg 3.4.2 退化（PRD P2 不承诺）；③ 安排 V10 SP1 真机的一次双击启动 + 真实录像播放/seek 复核；④ 择机重建陈旧基线。

---

## 附录 A：重包后聚焦回归（2026-12-08 20:40）

> 正文 §0–§11 描述的是**初版包**（sha256 `943810d7…ed4af477`，44,795,028 字节）。
> team-lead 批准文案修正后，工程师产出**新包**并覆盖了同一路径。本附录记录对新包的独立复核；正文原文保留不改动，便于追溯两个产物版本。**正文 §9.1 描述的问题已由本次修正关闭。**

### A.1 新产物指纹（QA 独立实测）

```
path = build/package/hqvplayer_0.2.4_amd64.deb
size = 44,774,288 字节          （初版 44,795,028，减少 20,740 字节）
mtime = 2026-12-08 20:37:50.948277478 +0800
sha256 = 0dffaf9fa6306aa6a963677ec0be676e86e11c8b9e74e80408024495d576417c
```

与工程师通报的新 sha256 一致。

### A.2 文案修正实测

新 `VersionManifest.txt`：

```
编译选项      : Ubuntu 18.04 bionic 预编译包（--enable-gpl --enable-libx264 --enable-libx265 --enable-shared；需按 GPL 边界核对）
GPL-only 选项 : OFF（必须为 OFF 方可打包）
授权核对提示：上方「GPL-only 选项」仅针对 app 自身编译选项；
随包预编译第三方库（FFmpeg / libmpv）的许可以其实际 configuration 为准，须单独核对。
打包前核对随包库的 --enable-gpl / --enable-nonfree 实际取值，并核对实际提交号。
```

`git diff HEAD -- cmake/VersionManifest.cmake.in` 确认通用提示由「须保持 LGPL 兼容」改为区分 app 自身选项与第三方库实际 configuration；`tools/compat227-build.sh:60` 的 `ffmpeg_config` 同步改为如实记录 flags。

交叉核对：包内 `ffmpeg -version` 第三行实测仍为 `--enable-gpl --enable-libx264 --enable-libx265 --enable-shared`（无 `--enable-nonfree`），与新 manifest 陈述一致。**§9.1 的不符项已消除。**

### A.3 聚焦回归结果（QA 独立跑，未采信工程师代跑结果）

| 项 | 实测 | 判定 |
|---|---|---|
| ELF 数量 | **104**（与初版一致） | ✅ |
| GLIBC 上限 | 分布仍为 2.2:8 / 2.4:4 / 2.14:73 / 2.15:2 / 2.16:1 / 2.17:6 / **2.27:10**；逐文件 `objdump -T` 表与初版 `diff` 为空；`readelf` 交叉核对一致 | ✅ |
| ldd 闭包 | 104/104 动态 ELF，`not found` **0** | ✅ |
| 版本五处 | CMakeLists 0.2.4 / PKG_VERSION 0.2.4 / README 0.2.4 / control 0.2.4 / manifest 0.2.4 | ✅ |
| RUNPATH | 源码三处 `$ORIGIN/../lib`；打包后 `[$ORIGIN/../lib:]` | ✅ |
| control Depends | `libc6, libstdc++6`（未变） | ✅ |
| 黑名单 | `git diff HEAD -- <指定路径>` 仍为 0 字节 | ✅ |
| 启动 sanity | V11 原生 offscreen，exit **124**（6s timeout），无 `symbol lookup` / `undefined symbol` / `version not found` / 崩溃 | ✅ |

### A.4 「仅文本变化、ELF 零变化」的独立佐证

工程师补交了采集文件 `.local-deps/compat227/.elf-hashes-before.txt` / `.elf-hashes-after.txt`。QA 独立核对：两文件各 **104 行**，`diff` 退出码 **0**、输出 0 字节；采样 `hqvplayer` = `58c9860e…b1f95`、`libqxcb.so` = `ba95dcb6…c0ce4b`，与当前包内文件重新 `sha256sum` 一致。

另从**未被重跑的构建输出目录**做第二路取证（不依赖工程师采集脚本）：

```
主程序 sha256（新包 vs build/kylin-compat227/bin/hqvplayer）：
  58c9860eda223c75bb333509a36dcce1bd5d0d79d49ae6eb145d0ff52d3b1f95  （两者一致）
包内 lib/ 与 build/kylin-compat227/lib/ 同名文件逐字节 cmp：
  same = 94, diff = 0
```

即新包内全部可比对 ELF 与重包前的构建产物逐字节一致；重包时文件 mtime 变为 20:37 属于重新复制，内容未变。结合 ELF 数量、GLIBC 逐文件表与初版完全相同，可支持「二进制零变化」的结论。

### A.5 附录判定

**路由仍为 `NoOne`。** 文案修正未引入任何功能回归；正文其余结论（AV1 退化、宿主库依赖、基线陈旧、无 V10 真机）继续有效。三项待办由 team-lead 决定：① 发布说明注明 AV1 退化；② 真机验证宿主库（重点 `libsmbclient.so.0`）；③ 择机重建基线。
