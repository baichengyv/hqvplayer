# QA 报告：银河麒麟 V10 SP1 兼容修复（HQvPlayer 0.2.4）

## 1. 结论摘要

| 项目 | 结果 |
|---|---|
| 修复版本 | 0.2.4（patch +1） |
| 产物 | `build/package/hqvplayer_0.2.4_amd64.deb`（43 MB，Version: 0.2.4） |
| 产物 sha256 | `0dffaf9fa6306aa6a963677ec0be676e86e11c8b9e74e80408024495d576417c`（授权文案修正后重包；旧值 `943810d7…ed4af477` 已失效） |
| 包内 104 个 ELF 的 GLIBC 符号上限 | **GLIBC_2.27**（0.2.3 为 GLIBC_2.38） |
| 动态库缺失（ldd not found） | 0 |
| 核心回归（权威入口 `tools/run_core_tests.sh`） | **12 程序 / 257 断言全绿**（V11 工具链与 bionic 工具链各跑一遍） |
| V11 本机启动 | 通过（offscreen/minimal 均持续运行至超时退出，非崩溃） |
| glibc 2.27 实加载器启动 | 通过（`minimal` 平台持续运行；详见 §5.4 环境限制） |
| 黑名单源码改动 | `git diff HEAD` 对 `src/core/**`、`src/probe/**`、`src/repair/**`、`src/player/**`、`src/ui/**`、`src/app/PlaybackController.cpp`、`tests/**`、`include/**` 均为空 |

**结论**：0.2.4 包已消除 V10 SP1 的 glibc 符号不兼容根因；V11 仍可启动，核心回归全绿。
**重要限制**：本机只有 V11（glibc 2.38），没有 V10 SP1 真机。V10 兼容性通过「用 bionic/glibc 2.27 工具链与运行库重建 + 对包内全部 ELF 做 objdump 符号核查 + 用 bionic 的 ld-2.27.so 真实加载器启动」三重证据支撑，尚未在 V10 SP1 桌面环境完成双击图标的端到端实测。

---

## 2. 根因复核

0.2.3 包（提交 `d1d7e63`）内 ELF 的 GLIBC 符号上限（本机 `objdump -T` 实测）：

| 文件 | 最高 GLIBC 符号 |
|---|---|
| `opt/hqvplayer/bin/hqvplayer` | GLIBC_2.38（`__isoc23_sscanf@GLIBC_2.38`） |
| `opt/hqvplayer/bin/ffmpeg` / `ffprobe` | GLIBC_2.34 |
| `lib/libmpv.so.1` | GLIBC_2.38 |
| `lib/libavcodec.so.60` | GLIBC_2.35 |
| `lib/libavfilter.so.9` / `libavformat.so.60` / `libavutil.so.58` | GLIBC_2.38 |
| `lib/libQt5Core.so.5.15.19` / `libQt5Gui.so.5.15.19` / `libQt5Network.so.5.15.19` | GLIBC_2.35 / 2.38 |
| `lib/platforms/libqlinuxfb.so` | GLIBC_2.38 |

其中 `__isoc23_sscanf`、`__isoc23_strtol(l)`、`__isoc23_strtoul(l)`、`__isoc23_vsscanf` 是 glibc 2.38 才引入的符号，glibc 2.27 中根本不存在。构建机为 V11（glibc 2.38），V10 SP1 约为 2.27，动态链接器在加载阶段即失败，进程在 `main()` 之前退出，所以表现为「双击完全无反应、无窗口、无弹窗」。这是构建环境问题，不是业务逻辑 bug。

---

## 3. 方案调研与选型

| 方案 | 评估结果 | 取舍 |
|---|---|---|
| A. patchelf/objcopy 改写 `.gnu.version` 需求 | 不可行：包内 `__isoc23_*` 是 2.38 全新符号，`stat`/`statx`/`__libc_single_threaded` 等在 2.27 中名称或版本节点不同，改写后运行时必然 `symbol lookup error` | 否决 |
| B. 包内自带 glibc 2.27 + 改 interpreter | 高风险：仍需同时改写所有版本节点与缺失符号；glibc 与 loader 必须严格配套 | 否决 |
| C. 用 METEC V10 软件源 10.1 的 Qt 5.12.8 / libmpv 0.32 | 已实测：该源码 suite 的 `libc6` 为 2.31，Qt 5.12.8 与 libmpv 0.32 均要求 `GLIBC_2.29`，仍高于 SP1 的 2.27 | 否决 |
| D. 用 Ubuntu 18.04 bionic（glibc 2.27）工具链与运行库**从同一份源码重建** | 根因层面消除高版本符号；glibc 向后兼容，V11 仍能运行 | **采用** |

补充验证：本机无 docker/podman/qemu/proot，无法用容器跑旧系统；但 `dpkg-deb --fsys-tarfile | tar -x` 与 `ld-2.27.so --library-path` 可在用户态构造出真实的 glibc 2.27 加载环境，足以做加载与启动验证。

---

## 4. 实施细节

### 4.1 构建环境隔离（无 sudo、不写系统目录）
- `tools/compat227-bootstrap.sh`：以独立 apt 配置从 `archive.ubuntu.com/ubuntu bionic` 下载 370 个 deb（146 MB），解包到 `.local-deps/compat227/root/`；修正 `.pc` 前缀、绝对符号链接、通用编译器名。
- `tools/compat227-build.sh`：用 `--sysroot=<compat root>` + `-B<gcc-7 dir>` 驱动 bionic GCC 7.3.0；`LD_LIBRARY_PATH` **只暴露** `libisl.so.19` / `libbfd-2.30-system.so` 隔离目录，绝不把 bionic libc/libstdc++ 注入 V11 的 cmake/coreutils。
- `tools/kylin-common.sh` 仅增加两处环境变量覆盖：`XC_DEPS_ROOT`、`XC_BUILD_DIR`，默认值与历史行为完全一致。
- `cmake/Dependencies.cmake` 最低 Qt 版本 `5.12 → 5.9`，以允许 V10 原生的 Qt 5.9.5 参与查找（5.15 仍是向下兼容超集）。

### 4.2 源码零改动前提下的 Qt 5.10 API 兼容
bionic Qt 5.9.5 缺少 `QMetaObject::invokeMethod(context, functor, type)`（Qt 5.10 引入），而 `src/ui/MainWindow.cpp` 有 4 处使用。该文件在黑名单内，不能改。
- `tools/compat227-patch-qt.sh` 只修改**解包到 `.local-deps/compat227` 的 Qt 头文件**，回移一个 template 重载；实现通过 `QTimer::singleShot(0, context, functor)`，与 4 处 `Qt::QueuedConnection` 调用语义一致。
- `CMakeLists.txt` 增加一段**仅在 `XC_COMPAT227_SHIM_HEADER` 环境变量存在时生效**的 `set_source_files_properties(... COMPILE_OPTIONS -include ...)`，只注入 `MainWindow.cpp`，默认 V11 构建完全不受影响。
- Qt 运行库未被修改，未引入 QML/Qt6/第三方测试框架。

### 4.3 自包含运行时闭包
bionic 的 Qt5/libmpv/FFmpeg 依赖 22 个 V11 系统已不再提供的旧 SO（`libjpeg.so.8`、`libicui18n.so.60`、`libx264.so.152`、`libavresample.so.3` 等）。`compat227-build.sh` 反复 `ldd` 收集缺失项，从 compat 前缀补齐（两轮共 25 个），再由既有 `tools/kylin-package.sh` 统一打进 `/opt/hqvplayer/lib`。glibc/libstdc++ 等基础库明确排除，由目标系统提供。

### 4.4 版本同步
`CMakeLists.txt` 0.2.4、`tools/kylin-package.sh` PKG_VERSION=0.2.4、`README.md` 安装命令 0.2.4；包内 `VersionManifest.txt` 与 `DEBIAN/control` 均为 0.2.4，编译器 GNU 7.3.0、Qt 5.9.5、libmpv 1.25.0、FFmpeg 7:3.4.2-2、提交号 `d1d7e63`、GPL-only=OFF、RUNPATH=`$ORIGIN/../lib`。

---

## 5. 验证数据

### 5.1 GLIBC 符号上限（权威指标）
对 0.2.4 包内 **104 个 ELF** 逐个 `objdump -T | grep -oE 'GLIBC_[0-9]+\.[0-9]+' | sort -V | tail -1`：

- 最高版本：**GLIBC_2.27**（`libavcodec.so.57`、`libavfilter.so.6`、`libavformat.so.57`、`libmpv.so.1`）
- 主程序 `hqvplayer`：**GLIBC_2.14**
- Qt5 各库：GLIBC_2.14 / 2.17
- ffmpeg/ffprobe：GLIBC_2.14 / 2.4
- 对比 0.2.3：最高 GLIBC_2.38（11 个 ELF 达到 2.38）

### 5.2 动态库闭包
对包内全部 ELF 以 `LD_LIBRARY_PATH=<pkg>/lib:<pkg>/lib/platforms` 执行 `ldd`：`not found` 计数 **0**。

### 5.3 核心回归
- `bash tools/run_core_tests.sh`（V11 环境）：**12 程序通过 / 0 失败，257 断言通过**
- `CXX=<bionic g++ wrapper> bash tools/run_core_tests.sh`：**12 程序通过 / 0 失败，257 断言通过**
- 12 个测试二进制 `objdump` 最高 GLIBC_2.14；用 bionic `ld-2.27.so` 加载运行：**12/12 通过**

### 5.4 启动实测
- V11 本机（glibc 2.38）：`QT_QPA_PLATFORM=offscreen` 启动 0.2.4 包内二进制，持续运行至 8 秒 timeout（exit 124），无崩溃、无符号错误。
- glibc 2.27 真实加载器：
  ```
  ld-2.27.so --library-path <bionic libs>:<pkg lib>:<pkg platforms> <pkg>/bin/hqvplayer
  ```
  - `QT_QPA_PLATFORM=minimal`：持续运行至 8 秒 timeout（exit 124），说明主程序、Qt5、libmpv 与全部 DT_NEEDED 库在 glibc 2.27 下完成加载并进入事件循环。
  - `QT_QPA_PLATFORM=offscreen` 在本混合测试环境中出现 Qt/Fontconfig 相关崩溃（`FcPattern object weight does not accept value`），原因是本机 V11 的字体/X11 配置与 bionic 库混用；该路径在 V11 原生环境下正常，不作为 V10 兼容性证据。

### 5.5 黑名单与版本一致性
- `git diff HEAD -- src/core src/probe src/repair src/player src/ui src/app/PlaybackController.cpp tests include` → 空（零改动）。
- 修改文件仅：`CMakeLists.txt`、`README.md`、`cmake/Dependencies.cmake`、`cmake/VersionManifest.cmake.in`、`tools/kylin-common.sh`、`tools/kylin-package.sh`，新增 `tools/compat227-*.sh` 三支构建脚本。
- `verify_baseline` 报 4 个 UI 文件哈希不一致，但 `git status` 显示其相对 HEAD 未改动。QA 侧 hash 溯源确认基线内容最晚对应 `467bed6`（12-07 19:50），早于 v0.2.0（`2c73fd8`，22:02），属于**历史遗留的基线陈旧**，非本次引入。未擅自改写基线文件。

---

## 6. 残留风险与待办

1. **无 V10 SP1 真机**：未做「双击图标 → 出现窗口 → 播放视频」的端到端实测。建议 QA 在 V10 SP1 上按 §5.1 的 objdump 结论复核并安装验证。
2. **第三方版本降级**：Qt 5.15.19 → 5.9.5、libmpv 0.37 → 0.27、FFmpeg 6.x → 3.4.2。源码使用的 API 均为稳定子集，构建与回归通过；但播放画质、seek、音画同步等需在实际样片上回归。
3. **Qt 头文件回移 shim**：`QTimer::singleShot` 与 Qt 5.10 原生 functor `invokeMethod` 在 `QueuedConnection` 语义上等价，但属于构建环境补丁；若后续升级到 Qt ≥5.10 应移除该 shim。
4. **授权边界（已修正文案，仍需人工核对）**：随包 bionic FFmpeg 3.4.2 实际 configuration 含 `--enable-gpl --enable-libx264 --enable-libx265 --enable-shared`，libmpv 0.27.2 亦为上游预编译包；`XC_ENABLE_GPL=OFF` 只约束 app 自身 CMake，不改变第三方库许可。发布前须按 GPL 边界完成书面核对（详见 §7）。
5. **AV1 解码能力退化**：FFmpeg 3.4.2 不含任何 av1 解码器（0.2.3 的 6.1.1 有 libdav1d/libaom-av1/av1/av1_cuvid/av1_qsv 五种）。H.264/HEVC/VP9 均在，编码+解码+seek 冒烟 3/3 通过；AV1 在 `docs/product/PRD-MVP.md:70` 为 P2「不承诺」，不阻塞发布，但发布说明宜提一句。
6. **宿主库依赖（V10 SP1 真机可执行检查项）**：本包并非二进制完全自包含——`DEBIAN/control` 只 `Depends: libc6, libstdc++6`，`ldd` 显示约 40 个非 glibc 库来自宿主（libX11.so.6、libasound.so.2、libGL.so.1、libass.so.9、libwayland-* 等），且 `libmpv.so.1` 直接 `DT_NEEDED libsmbclient.so.0`。团队判断这些属于 V10 SP1 桌面基础层，不补进包（避免引入新传递依赖链）。**V10 SP1 真机必须执行**：
   ```bash
   ldd /opt/hqvplayer/bin/hqvplayer | grep 'not found'
   # 重点关注 libsmbclient.so.0；若最小化安装缺失，需安装对应 samba 客户端库后再双击启动
   ```
   「ldd not found = 0」的结论仅在本机 V11 上成立，不能替代真机检查。
7. **包体积**：从 33 MB 增至 43 MB（补齐 25 个旧运行库），属预期代价。

---

## 7. 授权文案修正（交付前收尾）

QA 复核发现初版 0.2.4 包的 `VersionManifest.txt` 写「编译选项: Ubuntu 18.04 bionic 预编译包（LGPL 构建）」，但包内 `ffmpeg -version` 实际 configuration 含 `--enable-gpl --enable-libx264 --enable-libx265 --enable-shared`。这是 0.2.4 新增的具体断言，与事实不符（0.2.3 沿袭缺口但无此断言）。经 team-lead 批准，在**不迭代版本号（仍 0.2.4）**的前提下做一行文案修正并增量重打包：

- `tools/compat227-build.sh`：`ffmpeg_config` 改为如实记录实际 flags 并标注「需按 GPL 边界核对」。
- `cmake/VersionManifest.cmake.in`：通用提示改为明确区分 app 自身编译选项与随包预编译第三方库的实际 configuration。

验证数据：

| 项 | 结果 |
|---|---|
| 重包前/后 ELF 数量 | 104 / 104 |
| 重包前/后 104 个 ELF 的 sha256 逐个比对 | **完全一致（diff 为空）**，证明二进制零变化 |
| 新 manifest「编译选项」 | `Ubuntu 18.04 bionic 预编译包（--enable-gpl --enable-libx264 --enable-libx265 --enable-shared；需按 GPL 边界核对）` |
| 新 manifest「GPL-only 选项」 | OFF；通用提示已区分 app 与第三方库 |
| `dpkg-deb -f` Version / Depends | 0.2.4 / `libc6, libstdc++6`（未变） |
| RUNPATH | `$ORIGIN/../lib`（未变） |
| 核心回归补跑 | **12 程序 / 257 断言全绿** |
| 新包 sha256 | `0dffaf9fa6306aa6a963677ec0be676e86e11c8b9e74e80408024495d576417c` |

本次修正只改文本，未触碰任何业务源码、ELF 或依赖集合；QA 侧的聚焦复核见 `docs/qa/QA-REPORT-KYLIN-V0.2.4-COMPAT-VERIFY.md` 附录。

---

## 8. 复现命令

```bash
cd xinchuang-local-player
bash tools/compat227-bootstrap.sh all      # 首次：下载+解包+链接修复+Qt 补丁
bash tools/compat227-build.sh              # 构建 0.2.4 并打包
bash tools/run_core_tests.sh               # 12/257
bash tools/kylin-verify.sh                 # 既有综合验证入口
```
