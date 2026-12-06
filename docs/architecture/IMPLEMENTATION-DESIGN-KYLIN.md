# 银河麒麟移植增量实现设计（IMPLEMENTATION-DESIGN-KYLIN）

> 文档语言：简体中文
> 上游依据：`docs/product/PRD-KYLIN-INCREMENT.md`（§4 需求池 / §5 验收 / §6 环境约束与假设）、`IMPLEMENTATION-DESIGN.md`、`ADR-001` ~ `ADR-004`、`QA-REPORT.md`
> 设计性质：**严格增量**——只做构建 / 运行时 / 交付适配，不改业务算法
> 设计范围：R-KL-P0-01 ~ R-KL-P0-05 为主；R-KL-P1-01/02 在依赖齐备时按本设计执行；R-KL-P1-03 与 P2 项按 PRD 降级规则记录，不夸张承诺
> 本文是工程师批量实施 **唯一** 的麒麟适配实现依据；路径、环境变量名、脚本名为强约定

---

## 0. 设计目标与铁律

### 0.1 三个正交目标在本设计中的落点

| 目标 | 本设计给出的机制 | 对应验收 |
|---|---|---|
| A 能不能编 / 逻辑对不对 | 本地前缀工具链（g++）+ `kylin-env.sh` + 现有 `run_core_tests.sh` **原样复用** | A-01 / A-02 / A-03 |
| B 构建配置正确 | `cmake/Dependencies.cmake` 双模式查找 + 既有 INTERFACE 降级 + RUNPATH 不变 | A-04 |
| C 能交付 | 四个脚本 + 五项版本清单 + 已验证/未验证清单 | A-05 / A-06 |

### 0.2 铁律（任何违反即需单独评审）

1. **业务算法零改动**：`src/core/**`、`include/xinchuang/core/**`、`src/probe/**`、`src/repair/**`、`src/player/**`、`src/app/PlaybackController.cpp`、`src/ui/**`、`tests/**` 一律不改。
2. **不写系统目录**：所有下载物、解包物、构建物全部落在工作副本内；不使用 `sudo`，不写入 `/opt`、`/usr`、`/etc`。
3. **不引入新依赖**：不引入 QML / Qt6、第三方测试框架、第三方 JSON 库、GPL-only 编译开关。
4. **跳过不等于适配完成**：任何因依赖缺失而跳过的项，必须进入 A-06「未验证清单」并写明原因。
5. **源码改动最小化**：本设计只允许**一处**入口装配层源码改动（`src/app/main.cpp`，见 §5.2），且仅为配置注入；若工程师发现需要改动其它源码，必须停止并上报 team-lead 单独评审。

---

## 1. 变更范围与不变边界

### 1.1 允许改 / 允许新增的路径（白名单）

| 类别 | 路径 | 改动性质 |
|---|---|---|
| CMake 构建配置 | `CMakeLists.txt` | 仅补版本清单变量与本地前缀说明；不动分组与 RUNPATH |
| CMake 构建配置 | `cmake/Dependencies.cmake` | 双模式查找（本地前缀优先 + 系统回退）+ 降级日志 |
| CMake 构建配置 | `cmake/VersionManifest.cmake.in` | 补齐 FFmpeg 版本 / 编译选项 / 提交号三项 |
| CMake 构建配置 | `cmake/Toolchain-x86_64.cmake` | 仅增加本地 g++ 解析说明；保持 RUNPATH 两行原样 |
| CMake 构建配置 | `cmake/Packaging.cmake` | 保持原样即可（除非需记录来源，属可选） |
| 交付脚本（新增） | `tools/kylin-common.sh`、`tools/kylin-env.sh`、`tools/kylin-bootstrap.sh`、`tools/kylin-build.sh`、`tools/kylin-verify.sh`、`tools/kylin-deps.list` | 全新文件 |
| 交付脚本（可选改） | `tools/run_all_tests.sh` | 可选：`source kylin-env.sh` 后再跑；不改测试判定逻辑 |
| 忽略规则 | `.gitignore` | 增加 `.local-deps/` 与 `build/kylin/` 忽略项 |
| 运行时入口装配 | `src/app/main.cpp` | **唯一允许的源码改动**：env → AppConfig 路径注入、XDG 缓存目录、应用名；不改任何播放/探测/修复/缓存逻辑 |
| 文档（新增） | `docs/architecture/IMPLEMENTATION-DESIGN-KYLIN.md`、`docs/architecture/ADR-005-银河麒麟本地依赖前缀.md`、`docs/kylin/KYLIN-ADAPTATION-NOTES.md` | 本设计、ADR、适配说明 |
| 运行期产物（忽略） | `.local-deps/`、`build/kylin/` | 全部在工作副本内，不入库 |

### 1.2 禁止改动的路径（黑名单，硬边界）

```
include/xinchuang/core/**            src/core/**                （六个纯逻辑模块 + 公共类型）
include/xinchuang/probe/**           src/probe/**               （FfprobeRunner、JSON 解析）
include/xinchuang/repair/**          src/repair/**              （FfmpegRepairer）
include/xinchuang/player/**          src/player/**              （MpvPlayer.cpp 含第 118-119 行 wid 转换）
include/xinchuang/app/**             src/app/PlaybackController.cpp  （接口与编排；AppConfig.hpp 仅允许改注释）
include/xinchuang/ui/**              src/ui/**                  （VideoSurface.cpp、MainWindow.cpp 等）
tests/**                             （12 个测试程序、mini_test.hpp、三个 Fake 桩）
tools/run_core_tests.sh              （主验证入口必须原样复用，保证 12/257 基线不变）
docs/architecture/ADR-001 ~ ADR-004、docs/product/**、docs/qa/QA-REPORT.md
cmake/Toolchain-arm64.cmake、cmake/Toolchain-loongarch.cmake  （保持空占位）
```

> **不变边界的物理保证**：`tools/kylin-verify.sh` 在收尾时对上表黑名单路径做一次只读快照校验（如 `sha256sum` 清单与基线比对，基线由工程师在改动前生成并存入 `build/kylin/baseline.sha256`），若发现黑名单文件被改动则回归结论标记为「需复核」并退出非零。这是防止"顺手改业务代码"的机械防线。

---

## 2. 总体方案：本地依赖前缀与环境变量隔离

### 2.1 本地前缀布局（全部落在工作副本内）

采用工作副本根目录下的 `.local-deps/`，逻辑根为 `usr/`，与 Debian 包内路径一一对应：

```
<xinchuang-local-player>/
├── .local-deps/                          # 全部依赖与下载物；不入库
│   ├── debs/                             # apt-get download 得到的 .deb 原始缓存（可复核来源）
│   ├── root/                             # dpkg-deb -x 解包根
│   │   └── usr/
│   │       ├── bin/                      # g++ / g++-12 / cmake / ctest / qmake / moc / rcc / uic
│   │       ├── include/                  # Qt5 头、mpv/client.h、C++ 标准库头
│   │       ├── lib/x86_64-linux-gnu/     # .so / .a / pkgconfig/*.pc / cmake/Qt5*/ / qt5/plugins/
│   │       └── share/                    # cmake-data 等
│   ├── bootstrap.log                     # 分阶段下载/解包/校验日志
│   └── baseline.sha256                   # 黑名单文件基线（改动前生成）
├── build/
│   ├── core-tests/                       # run_core_tests.sh 原样输出（12 个可执行程序）
│   └── kylin/                            # CMake 构建树；bin/ 与 lib/ 供 RUNPATH 使用
├── tools/kylin-*.sh                      # 交付脚本
└── tools/kylin-deps.list                 # 包清单（按阶段分组）
```

**约定变量**（所有脚本共享，由 `kylin-common.sh` 定义，`kylin-env.sh` 导出）：

| 变量 | 取值 | 用途 |
|---|---|---|
| `XC_ROOT` | 脚本所在目录的上一级（工作副本根，绝对路径） | 一切相对路径的锚点 |
| `XC_DEPS_ROOT` | `${XC_ROOT}/.local-deps/root` | dpkg 解包根 |
| `XC_DEPS_USR` | `${XC_DEPS_ROOT}/usr` | **CMAKE_PREFIX_PATH 必须指向这一层** |
| `XC_ARCH_LIB` | `lib/x86_64-linux-gnu` | Debian multiarch 目录名（由 `dpkg --print-architecture` 推导，不硬编码） |
| `XC_DEBS_DIR` | `${XC_ROOT}/.local-deps/debs` | .deb 缓存 |
| `XC_BUILD_DIR` | `${XC_ROOT}/build/kylin` | CMake 构建树 |

### 2.2 环境变量隔离策略（`tools/kylin-env.sh` 的职责）

该脚本设计为 **被 source**（`source tools/kylin-env.sh`），不直接执行；直接在子 shell 执行将不起隔离作用，须在脚本头部打印提示并 `return`/`exit 1` 明确报错。

导出项（幂等：重复 source 时先剔除自身注入的路径片段再前置）：

```bash
export PATH="${XC_DEPS_USR}/bin:${PATH}"                       # g++ / cmake / qmake / moc
export CMAKE_PREFIX_PATH="${XC_DEPS_USR}${CMAKE_PREFIX_PATH:+:${CMAKE_PREFIX_PATH}}"
export PKG_CONFIG_PATH="${XC_DEPS_USR}/${XC_ARCH_LIB}/pkgconfig:${XC_DEPS_USR}/lib/pkgconfig:${XC_DEPS_USR}/share/pkgconfig${PKG_CONFIG_PATH:+:${PKG_CONFIG_PATH}}"
export CPLUS_INCLUDE_PATH="${XC_DEPS_USR}/include${CPLUS_INCLUDE_PATH:+:${CPLUS_INCLUDE_PATH}}"
export LIBRARY_PATH="${XC_DEPS_USR}/${XC_ARCH_LIB}:${XC_DEPS_USR}/lib${LIBRARY_PATH:+:${LIBRARY_PATH}}"
export LD_LIBRARY_PATH="${XC_DEPS_USR}/${XC_ARCH_LIB}:${XC_DEPS_USR}/lib${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
export QT_QPA_PLATFORM_PLUGIN_PATH="${XC_DEPS_USR}/${XC_ARCH_LIB}/qt5/plugins/platforms"
export CXX="${XC_DEPS_USR}/bin/g++"                             # run_core_tests.sh 读取 CXX
export CC="${XC_DEPS_USR}/bin/gcc"
export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-xcb}"               # 见 §5.3；可被外部覆盖
# 运行时路径注入（可选，见 §5.2）：
# export XC_FFPROBE="${XC_DEPS_USR}/bin/ffprobe"   # 或系统 /usr/bin/ffprobe
# export XC_FFMPEG="${XC_DEPS_USR}/bin/ffmpeg"
# export XC_CACHE_DIR="${HOME}/.cache/xinchuang-local-player/proxy"
```

**不写系统目录的实现保证**：脚本内禁止出现 `sudo`、`apt install`、`dpkg -i`、`make install`、`cmake --install`；`kylin-verify.sh` 用 `grep` 静态扫描四个脚本，命中即失败。

**可复现性校验（A-03）**：`kylin-env.sh` 末尾自检并打印三行（不通过则明确报错退出）：
```
[env] g++        -> ${XC_DEPS_USR}/bin/g++       (12.2.0)
[env] cmake      -> ${XC_DEPS_USR}/bin/cmake     (3.28.3)
[env] pkg-config Qt5Widgets -> 5.15.19 / mpv -> 0.32.0   # 缺依赖时打印「未解包，阶段 C 未执行」
```
> 阶段 A/B 尚未执行时，`pkg-config` 一行允许打印「未具备（非失败）」，但 g++/cmake 行必须来自本地前缀，否则退出非零。

### 2.3 `apt-get download` 递归依赖获取策略（无 `apt-rdepends` 时）

**（1）首选：`apt-cache depends` 做 BFS 闭包**

`apt-cache depends` 是 apt 自带工具，无需 root、无需额外包，替代 `apt-rdepends`：

```
种子包（按阶段）：
  A 编译器 : g++
  B 构建器 : cmake
  C GUI    : qtbase5-dev, qtbase5-dev-tools, qt5-qmake, libmpv-dev, libmpv1
```

算法（`kylin-bootstrap.sh` 内实现，`kylin-common.sh` 提供函数 `resolve_closure`）：

1. 对每个种子及新发现的包执行 `apt-cache depends <pkg>`；
2. 只取 `Depends:` 与 `PreDepends:` 行，去掉 `|` 备选分支（取第一个在 `apt-cache policy` 中有候选版本者）、去掉 `:any` / `:amd64` 限定后缀；
3. 跳过虚拟包（`apt-cache show <pkg>` 无 `Filename:` 字段者）与 `<<break>>` 之类标记行；
4. 加入集合后继续 BFS，直到不再出现新包；用关联数组去重并排序，保证可复现；
5. 下载：`(cd "${XC_DEBS_DIR}" && apt-get download "${packages[@]}")`，只下载不安装；对每个已存在的 `.deb` 用 `sha256sum` 比对跳过，支持断点重跑；
6. 解包：`dpkg-deb -x "${deb}" "${XC_DEPS_ROOT}"`，逐包记录到 `bootstrap.log`。

**（2）备选：缺库反查（当 BFS 闭包仍缺 `.so` 时）**

`apt-file` 通常未安装，故采用不依赖它的做法：
- 对 `${XC_DEPS_USR}/bin/{g++,cmake,qmake}` 与 `libmpv.so` 运行 `ldd`，收集 `not found` 的库名；
- 在已下载的 `.deb` 中用 `dpkg-deb -c` 的 `PEEK` 缓存建索引，命中则记录来源包；未命中则用 `apt-cache search <库名>` 找到候选包加入闭包，回到步骤 5；
- 仍无法解析则**明确失败**并写入 `bootstrap.log`，交由 PRD §5.2 降级验收，不静默跳过。

**（3）分阶段、可独立失败**

| 阶段 | 包种子 | 解锁的验收 |
|---|---|---|
| A | `g++`（含 `g++-12`、`libstdc++-12-dev`、`gcc-12`、`libc6-dev`、`linux-libc-dev`、`binutils` 等传递依赖） | A-01 / A-02 的纯逻辑 257 断言 |
| B | `cmake`（含 `cmake-data` 及运行时库） | A-04 的 CMake 配置降级路径 |
| C | `qtbase5-dev`、`qtbase5-dev-tools`、`qt5-qmake`、`libmpv-dev`、`libmpv1`（含 Qt 平台插件、xkbcommon、GL 等传递依赖） | A-04 前半、R-KL-P1-01/02 的 GUI 构建与窗口嵌入 |

阶段 A 失败 → 目标 A 无法达成，属本轮阻断；阶段 B 失败 → 按降级验收走 `run_core_tests.sh`；阶段 C 失败 → GUI 相关项全部进「未验证清单」，core 结论不受影响。**每阶段单独打印 PASS/FAIL 与原因，禁止"整体跳过"。**

### 2.4 `dpkg-deb -x` 解包与 pkg-config `.pc` 重定向

**（1）解包**：`dpkg-deb -x` 只解文件不跑 maintainer script，天然无需 root、不写系统目录；解包根固定为 `XC_DEPS_ROOT`。多架构目录 `${XC_ARCH_LIB}` 由 `dpkg --print-architecture` + `x86_64-linux-gnu` 推导，避免把 `x86_64-linux-gnu` 硬编码到所有路径（保留 `XC_ARCH_LIB` 单变量便于日后改架构）。

**（2）`.pc` 文件前缀改写**（`kylin-common.sh` 提供 `rewrite_pc_files`）：

Debian 的 `mpv.pc` / `Qt5Core.pc` 等典型内容为 `prefix=/usr`、`libdir=${prefix}/lib/x86_64-linux-gnu`。若只设 `PKG_CONFIG_PATH` 而不改写，`pkg-config --cflags mpv` 会返回 `/usr/include`，`--libs` 会返回 `-L/usr/lib/...`，链接将回退到系统路径（甚至找不到开发包）。因此解包后必须对本地前缀内的全部 `.pc` 做原地改写：

```
for pc in ${XC_DEPS_USR}/${XC_ARCH_LIB}/pkgconfig/*.pc ${XC_DEPS_USR}/lib/pkgconfig/*.pc; do
    sed -i "s|^prefix=/usr[[:space:]]*$|prefix=${XC_DEPS_USR}|" "$pc"
    sed -i "s|^prefix=/usr/[[:space:]]*$|prefix=${XC_DEPS_USR}/|" "$pc"
done
```

- `exec_prefix=${prefix}` / `libdir=${prefix}/...` 为相对展开，无需改动；
- 改写是幂等的（再次执行时已无 `prefix=/usr` 行）；
- 记录改写文件清单到 `bootstrap.log`，便于复盘；
- **不用** `PKG_CONFIG_SYSROOT_DIR` 替代改写：它对 CMake 的 `find_package(Qt5)` 无帮助，且易与 Qt 相对路径逻辑冲突。

**（3）Qt CMake 配置无需改写**：`Qt5Config.cmake` / `Qt5CoreConfig.cmake` 位于 `${XC_DEPS_USR}/${XC_ARCH_LIB}/cmake/Qt5*`，内部用相对自身位置推算前缀，故只要 `CMAKE_PREFIX_PATH=${XC_DEPS_USR}` 即可正确定位；但 `qmake`（`qt5-qmake` 包）与 `moc`（`qtbase5-dev-tools` 包）必须在 `PATH` 中，AUTOMOC 才能工作。

**（4）绝对符号链接检查**：`dpkg-deb -x` 对跨包绝对符号链接（指向 `/lib/...`）不会自动重定向。解包后扫描 `${XC_DEPS_ROOT}` 下以 `/` 开头的链接目标，若指向系统绝对路径，改写为 `${XC_DEPS_ROOT}` 前缀（逐条记日志）；无法安全改写的删链并记录，避免误链系统库。

---

## 3. CMake 适配设计

### 3.1 `cmake/Dependencies.cmake` 双模式查找

目标：**同一份 CMake 逻辑同时支持本地解包前缀与系统安装**，本地前缀优先、系统回退，且任何查找失败都不 `FATAL_ERROR`。

```
关键点：
1) find_package(Qt5 5.12 COMPONENTS Core Gui Widgets QUIET)
   - 依赖 CMAKE_PREFIX_PATH=${XC_DEPS_USR}（由 kylin-env.sh 导出），CMake 会按
     <prefix>/lib/x86_64-linux-gnu/cmake/Qt5*/ 定位配置；
   - 若未 source env 且系统恰好装有 Qt5，则回退到系统 Qt5 —— 但运行期需核对
     RUNPATH/ldd 不出现系统组件；本轮推荐始终 source env。
   - 保留 CMAKE_AUTOMOC ON（仅 Qt5_FOUND 时）。
2) find_package(PkgConfig QUIET) -> pkg_check_modules(MPV QUIET mpv)
   - 依赖 PKG_CONFIG_PATH 指向已改写的 .pc；
   - 从 MPV_VERSION 与 MPV_LIBRARY_DIRS 取值供版本清单与链接。
3) 增加显式状态日志（不 silent fallthrough）：
   [deps] Qt5   : LOCAL(<XC_DEPS_USR>) / SYSTEM / MISSING (原因)
   [deps] libmpv: LOCAL(<XC_DEPS_USR>) / SYSTEM / MISSING (原因)
   判定 LOCAL/SYSTEM 的方法：把 Qt5_DIR / MPV_LIBRARY_DIRS 与 XC_DEPS_USR 做前缀比较。
4) 保持 CMAKE_BUILD_RPATH / CMAKE_INSTALL_RPATH = "$ORIGIN/../lib" 两行原样不变。
5) 可选：把 FFmpeg 版本、编译选项、源码修订号从环境变量读入 CMake 变量
   XC_FFMPEG_VERSION / XC_FFMPEG_CONFIG / XC_SOURCE_REVISION，供 §3.3 版本清单使用。
```

### 3.2 可选依赖缺失时的降级目标（沿用现有结构，不重写）

现有 `CMakeLists.txt` 已具备正确的降级骨架，本轮**保留并验证**：

| 依赖组合 | `xc_core` | `xc_player` | `xc_ui` | GUI 可执行文件 | core-tests |
|---|---|---|---|---|---|
| Qt5 ✓ / libmpv ✓ | 静态库 | 链接 libmpv | 链接 Qt5::Widgets | **产出** | 产出 |
| Qt5 ✗ / libmpv ✓ | 静态库 | 链接 libmpv | `INTERFACE` 降级 | 跳过（打印 STATUS） | 产出 |
| Qt5 ✓ / libmpv ✗ | 静态库 | `INTERFACE` 降级 | 链接 Qt5::Widgets | 跳过（打印 STATUS） | 产出 |
| Qt5 ✗ / libmpv ✗ | 静态库 | `INTERFACE` 降级 | `INTERFACE` 降级 | 跳过（打印 STATUS） | **产出（A-04 降级路径）** |

- `xc_app` 始终构建：`src/app/*.cpp` 排除 `main.cpp`，桩为 header-only，无外部 SDK 符号；
- `enable_testing()` + `add_subdirectory(tests)` 不受依赖影响；CTest 仅注册 6 个工程师 core 测试，QA 6 个集成测试由 `run_core_tests.sh` 覆盖，两者不冲突（A-01 以 `run_core_tests.sh` 输出为准）；
- **禁止**把 `QUIET` 改成 `REQUIRED`，禁止把 `INTERFACE` 降级分支删除。

### 3.3 版本清单补齐（A-05 五项）

现状：`cmake/VersionManifest.cmake.in` 只有 Qt5/libmpv/GPL/RUNPATH/编译器/架构/时间，**缺 FFmpeg 版本、编译选项、提交号**三项，不满足 A-05。补齐方案（只改模板与顶层变量定义，不碰业务）：

```
FFmpeg 版本    : @XC_FFMPEG_VERSION@     # 由 kylin-build.sh 传入 -DXC_FFMPEG_VERSION=$(ffmpeg -version | head -1 ...)
编译选项      : @XC_FFMPEG_CONFIG@      # 由 -DXC_FFMPEG_CONFIG=... 传入；含 GPL/nonfree 开关摘要
提交号        : @XC_SOURCE_REVISION@    # 由 -DXC_SOURCE_REVISION=... 传入
```

**保守假设**：当前工作副本**不是 git 仓库**（已核验 `git rev-parse` 失败），因此提交号默认取 `XC_SOURCE_REVISION=v0.1-P0-MVP-baseline`；`kylin-build.sh` 若检测到 `.git` 存在则改用 `git rev-parse --short HEAD`，并在版本清单中标注取值来源。这项假设写入 §9 待明确事项。

`XC_ENABLE_GPL` 必须保持 `OFF`（`cmake/Packaging.cmake` 已有阻断逻辑，原样保留）。

### 3.4 RUNPATH 保持方式

- 三处既有定义（`CMakeLists.txt:18-20`、`cmake/Dependencies.cmake:22-23`、`cmake/Toolchain-x86_64.cmake:7-8`）**一字不改**；
- GUI 链接产生的 `bin/xinchuang-local-player` 用 `readelf -d` 校验 `RUNPATH`/`RPATH` 行恰为 `$ORIGIN/../lib`；
- 解包出的 Qt/libmpv/libav* 共享库在阶段 C 由 `kylin-build.sh` 复制到 `${XC_BUILD_DIR}/lib/`（软链或实文件），使 `$ORIGIN/../lib` 能解析到**本地**库；验证期同时保留 `LD_LIBRARY_PATH` 指向本地前缀作为双保险；
- `ldd` 断言：不得出现 `/usr/lib*/**libmpv*`、`libvlc*`、`libavcodec*`、`libavformat*`、`libavutil*` 等系统路径；出现即验证失败并写明原因。

---

## 4. 运行时适配设计

### 4.1 窗口句柄嵌入（Wayland / X11）

**现状链路**（只读，不改）：
`VideoSurface::windowHandleValue()` → `static_cast<std::uintptr_t>(winId())` → `MainWindow.cpp:38` `reinterpret_cast<void*>` → `PlaybackController::attachVideoWindow(void*)` → `MpvPlayer::initialize()` 第 118-119 行 `reinterpret_cast<std::int64_t>` → mpv 属性 `wid`。

**关键事实与对策**：
- mpv 的 `wid` 嵌入依赖 **原生 X11 XID**（win32 上为 HWND）；纯 Wayland 会话下 `QWidget::winId()` 返回的是 Qt 内部标识，不是 XID，mpv 无法据此嵌入；
- 本机实测 `XDG_SESSION_TYPE=wayland`、`WAYLAND_DISPLAY=wayland-0`，同时 `DISPLAY=:0` 存在（X11 兼容层可能存在，属 PRD 假设 C）；
- **不改源码**的对策：由 `kylin-env.sh` / `kylin-run.sh` 设置 `QT_QPA_PLATFORM=xcb` 强制 Qt 走 XCB 平台插件，使 `winId()` 返回真实 XID，`wid` 链路原样可用；同时设置 `QT_QPA_PLATFORM_PLUGIN_PATH` 指向解包出的 `qt5/plugins/platforms`；
- 回退顺序：`xcb` 优先 → 若 X11 兼容层不可用且 Wayland 插件可用，尝试 `wayland`（此时**明确记录 mpv 嵌入未验证**，因为 `wid` 在 Wayland 下不成立）→ 两者皆不可用则 GUI 验证记为未验证项；
- `MpvPlayer.cpp:118-119` 的 `void*`→`int64_t` 转换在 xcb 下与基线一致，**不改**。

### 4.2 ffmpeg / ffprobe 路径注入

**现状**：`AppConfig` 默认 `ffprobePath=/opt/xinchuang-local-player/bin/ffprobe`、`ffmpegPath=/opt/.../ffmpeg`；`FfprobeRunner.cpp:182` 与 `FfmpegRepairer.cpp:58` 使用 `execvp(argv[0], argv)`，`argv[0]` 即配置路径。无 root 时 `/opt/...` 不存在，必须注入。

**设计（零业务逻辑改动）**：仅在 `src/app/main.cpp` 装配处增加环境变量读取：

```
XC_FFPROBE  -> config.ffprobePath   （未设置时保留基线默认 /opt/...）
XC_FFMPEG   -> config.ffmpegPath    （未设置时保留基线默认 /opt/...）
XC_CACHE_DIR-> config.cacheDir      （见 §4.3）
QCoreApplication::setApplicationName("xinchuang-local-player")  （使 QStandardPaths 落到应用名目录）
```

- `kylin-env.sh` 默认把 `XC_FFPROBE` / `XC_FFMPEG` 指向本地解包前缀 `${XC_DEPS_USR}/bin/ffprobe|ffmpeg`（若阶段 C 未解包，则指向系统 `/usr/bin/ffprobe|ffmpeg`，因二者已存在且 `execvp` 可用，并记录该取值）；
- 由于用的是 `execvp`，也可注入**裸命令名** `ffprobe` / `ffmpeg`，此时由 `PATH` 解析到本地前缀 `bin/`——这为"不想在入口读 env"的极端情形提供了备选，但本设计仍采用显式 env 注入，便于版本清单核对；
- `AppConfig.hpp` 仅允许把默认值注释补充为"可由入口 env 覆盖"，不改字段与语义；
- **禁止**改 `FfprobeRunner.cpp` / `FfmpegRepairer.cpp` 的调用参数逻辑。

### 4.3 XDG 缓存目录

**现状**：`main.cpp` 用 `QStandardPaths::writableLocation(CacheLocation)`，未设置应用名时可能落到 `~/.cache` 根；`PlaybackController::proxyPathFor()` 直接把 `<fp16>.mp4` 放在 `cfg.cacheDir` 下（无 `proxy` 子目录）。

**设计**（在 §4.2 同一处入口装配完成）：
- 目录约定：`${XDG_CACHE_HOME:-$HOME/.cache}/xinchuang-local-player/proxy`（PRD §6.3 允许 XDG 等价）；
- `XC_CACHE_DIR` 若设置则优先；否则按上式计算；`main.cpp` 用 `QDir().mkpath()` 创建；
- 不改 `PlaybackController` 的路径拼接逻辑（仍为 `cacheDir + "/" + fp16 + ".mp4"`）；
- 配额仍为 `kDefaultQuotaBytes`（2 GB），不改 `AppConfig` 默认字段。

---

## 5. 脚本设计（四个脚本 + 一个共享头）

### 5.1 `tools/kylin-common.sh`（共享函数库）

职责：定义 §2.1 全部路径变量；提供 `log()`、`fail()`、`resolve_closure()`、`download_stage()`、`unpack_all()`、`rewrite_pc_files()`、`fix_absolute_symlinks()`、`verify_stage()`、`snapshot_baseline()`、`check_no_system_writes()`。被其余四个脚本 `source`，不单独执行。失败行为：函数内部遇错即返回非零并写 `bootstrap.log`，由调用方决定是否 fail-fast。

### 5.2 `tools/kylin-env.sh`（环境变量隔离）

职责：见 §2.2；**被 source**；幂等；自检本地 g++/cmake/pkg-config 解析来源。
失败行为：直接执行（非 source）→ 打印用法并退出 1；本地 g++/cmake 未来自前缀 → 打印明确错误并退出 1；阶段 C 未解包时 pkg-config 行打印"未具备（非失败）"，不阻断 core 验收。

### 5.3 `tools/kylin-bootstrap.sh`（下载与解包）

职责：按 §2.3 阶段 A/B/C 顺序执行 BFS 闭包解析 → `apt-get download` → `dpkg-deb -x` → `.pc` 改写 → 绝对符号链接修复 → 阶段自检；在改动前生成 `baseline.sha256`。
失败行为：
- 分阶段打印 `[bootstrap] 阶段A 编译器 ... PASS/FAIL(原因)`，阶段 A 失败即整体退出 1（目标 A 阻断）；
- 阶段 B/C 失败只标记该阶段 FAIL 并继续尝试下一阶段，最终汇总退出码取"是否存在 A 阶段失败"（B/C 失败不使脚本在 core 路径上失败，但必须在日志与适配说明中逐条记录）；
- 网络/apt 源不可用时打印 `假设 A 不成立` 并给出手工获取 .deb 的指引（记录来源），不静默跳过。

### 5.4 `tools/kylin-build.sh`（构建）

职责：source env → 生成 `baseline.sha256`（若尚未生成）→ 运行
```
cmake -S "${XC_ROOT}" -B "${XC_BUILD_DIR}" \
      -DCMAKE_TOOLCHAIN_FILE="${XC_ROOT}/cmake/Toolchain-x86_64.cmake" \
      -DXC_BUILD_TESTS=ON \
      -DXC_FFMPEG_VERSION="..." -DXC_FFMPEG_CONFIG="..." -DXC_SOURCE_REVISION="..."
cmake --build "${XC_BUILD_DIR}" --parallel
```
→ 阶段 C 齐备时复制 Qt/libmpv/libav* 库到 `${XC_BUILD_DIR}/lib/`。
失败行为：`xc_core` / `xc_app` / `xc_player`(若有 libmpv) / core-tests 任一构建失败 → 退出 1；GUI 目标因缺 Qt5/libmpv 被 CMake 主动跳过 → 打印 STATUS 并继续，退出码 0（符合 A-04 降级路径）。

### 5.5 `tools/kylin-verify.sh`（回归验证）

职责：source env → 按序执行
1. 静态扫描四个脚本，确认无 `sudo` / `apt install` / `dpkg -i` / `make install` / `cmake --install`；
2. 黑名单 `sha256` 比对（业务源码零改动）；
3. `bash tools/run_core_tests.sh`，校验输出含「测试程序通过 12 个，失败 0 个」且退出码 0；逐程序捕获「断言通过 N，失败 0」并求和，断言总数须为 257；
4. `for i in 1..5; do build/core-tests/test_qa_playback_controller; done`，5 次退出码均 0；
5. CMake 降级路径验证：在临时构建树中屏蔽 `CMAKE_PREFIX_PATH`/`PKG_CONFIG_PATH` 后重新配置，确认仍能生成 core-tests；
6. 若 GUI 可执行文件存在：`readelf -d` 校验 RUNPATH=`$ORIGIN/../lib`，`ldd` 校验不出现系统 mpv/vlc/ffmpeg 共享库，尝试 `QT_QPA_PLATFORM=xcb` 启动（有显示环境时）；
7. 版本清单五项字段存在性检查；
8. 生成 `build/kylin/verify-summary.txt` 与 `docs/kylin/KYLIN-ADAPTATION-NOTES.md` 的「已验证 / 未验证」逐条清单（未验证项写明原因与对应 PRD 编号）。

失败行为：步骤 1-4 任一失败 → 退出 1（主验收 A-01/A-02 未过）；步骤 5 失败 → 退出 1（A-04 降级路径未过）；步骤 6-7 因依赖缺失无法执行 → 不使脚本失败，但必须在未验证清单中逐条写明；不得把"跳过"写成"通过"。

---

## 6. 数据结构与接口

### 6.1 结论：零新增 C++ 接口、零新增数据结构

本轮不新增任何 `include/xinchuang/**` 头、不新增类、不改函数签名。所有适配通过：环境变量、CMake 变量、脚本、以及 `main.cpp` 内对**既有** `AppConfig` 字段的赋值完成。`AppConfig.hpp` 字段保持不变。

### 6.2 工具链组件图（Shell 层逻辑组件，非业务类）

```mermaid
classDiagram
    class KylinCommon {
        +paths: XC_ROOT, XC_DEPS_ROOT, XC_DEPS_USR, XC_ARCH_LIB
        +log(msg)
        +fail(msg)
        +resolve_closure(seed_pkgs) list
        +download_stage(stage) list
        +unpack_all(debs)
        +rewrite_pc_files()
        +fix_absolute_symlinks()
        +snapshot_baseline()
        +check_no_system_writes()
    }
    class KylinEnv {
        +source_only: bool
        +export_isolated_paths()
        +export_qt_platform_fallback()
        +self_check() bool
    }
    class KylinBootstrap {
        +stageA_gpp()
        +stageB_cmake()
        +stageC_qt_mpv()
        +verify_stage(stage) bool
    }
    class KylinBuild {
        +run_cmake_configure()
        +run_cmake_build()
        +copy_runtime_libs()
    }
    class KylinVerify {
        +check_no_root_writes() bool
        +check_baseline() bool
        +run_core_tests_12_257() bool
        +run_stability_5x() bool
        +check_cmake_degrade() bool
        +check_rpath_and_ldd() bool
        +write_adaptation_notes()
    }
    class LocalPrefix {
        +debs_dir
        +usr_bin
        +usr_include
        +usr_lib_with_pc
    }
    class CMakeConfig {
        +find_Qt5_dual_mode()
        +find_mpv_via_pkgconfig()
        +degrade_to_interface_targets()
        +keep_runpath_origin()
    }
    class RuntimeAdapter {
        +inject_ffprobe_ffmpeg_from_env()
        +set_xdg_cache_dir()
        +choose_qt_qpa_platform()
    }

    KylinEnv ..> KylinCommon : source
    KylinBootstrap ..> KylinCommon : source
    KylinBuild ..> KylinEnv : source
    KylinVerify ..> KylinEnv : source
    KylinBootstrap --> LocalPrefix : 下载解包到
    KylinBuild --> CMakeConfig : 驱动
    KylinBuild --> RuntimeAdapter : 由 main.cpp 承接
    KylinVerify --> CMakeConfig : 校验降级与 RUNPATH
    KylinVerify --> LocalPrefix : 校验工具来源
```

> 该图仅描述脚本职责边界，便于工程师按模块批量实现；**不是业务类图**，不对应任何新增 C++ 类型。

---

## 7. 程序调用流程（bootstrap → env → build → verify）

```mermaid
sequenceDiagram
    autonumber
    actor E as 交付工程师
    participant B as kylin-bootstrap.sh
    participant A as apt-cache / apt-get / dpkg-deb
    participant P as .local-deps 本地前缀
    participant V as kylin-env.sh (被 source)
    participant R as kylin-build.sh
    participant C as cmake / make
    participant M as src/app/main.cpp (装配)
    participant Z as kylin-verify.sh
    participant T as tools/run_core_tests.sh

    E->>B: bash tools/kylin-bootstrap.sh
    B->>B: snapshot_baseline() 记录业务源码 sha256
    loop 阶段 A/B/C
        B->>A: apt-cache depends BFS 求闭包
        A-->>B: 包名集合（含传递依赖）
        B->>A: apt-get download 到 .local-deps/debs
        A-->>B: .deb 文件
        B->>A: dpkg-deb -x 解包到 .local-deps/root
        B->>P: rewrite_pc_files() + fix_absolute_symlinks()
        B->>B: verify_stage() 打印 PASS/FAIL(原因)
    end
    E->>V: source tools/kylin-env.sh
    V->>P: 前置 PATH/CMAKE_PREFIX_PATH/PKG_CONFIG_PATH/...
    V->>V: self_check() 确认 g++/cmake 来自本地前缀
    V-->>E: [env] 三行解析结果
    E->>R: bash tools/kylin-build.sh
    R->>V: source env
    R->>C: cmake -S . -B build/kylin -DXC_* ...
    C->>C: find_package(Qt5) / pkg_check_modules(mpv) 双模式查找
    alt 依赖齐备
        C-->>R: core + GUI 目标均生成
    else 依赖缺失
        C-->>R: INTERFACE 降级，GUI 跳过，core-tests 仍生成
    end
    R->>C: cmake --build --parallel
    C-->>R: bin/xinchuang-local-player（若有）/ core-tests
    R->>P: 复制 Qt/mpv/libav 库到 build/kylin/lib（阶段 C）
    Note over M: 运行期：main.cpp 读 XC_FFPROBE/XC_FFMPEG/XC_CACHE_DIR 注入 AppConfig；QT_QPA_PLATFORM=xcb 保证 winId 为 XID
    E->>Z: bash tools/kylin-verify.sh
    Z->>V: source env
    Z->>Z: 静态扫描无 root 写入 + baseline 比对
    Z->>T: bash tools/run_core_tests.sh（原样复用）
    T-->>Z: 12 程序通过 / 失败 0（断言合计 257）
    Z->>Z: test_qa_playback_controller 连跑 5 次
    Z->>C: 屏蔽前缀后重新配置，验证降级路径
    Z->>Z: readelf RUNPATH + ldd 系统库检查 + 版本清单五项
    Z-->>E: verify-summary.txt + KYLIN-ADAPTATION-NOTES.md（已验证/未验证逐条）
```

---

## 8. 有序任务列表（T1 ~ T5，按依赖顺序，工程师可批量实现）

> 任务划分遵循：第一项必须是基础设施；每项至少 3 个相关文件；按模块/层次分组；除 T1 外不堆 linear 链。

### T1 — 项目基础设施：本地前缀骨架、共享函数与隔离环境

- **优先级**：P0（阻断，最先）
- **前置依赖**：无
- **涉及文件**：`tools/kylin-common.sh`（新增）、`tools/kylin-env.sh`（新增）、`tools/kylin-deps.list`（新增）、`.gitignore`（改：忽略 `.local-deps/`、`build/kylin/`）、`docs/architecture/ADR-005-银河麒麟本地依赖前缀.md`（新增，记录决策）
- **实现要点**：按 §2.1 建立路径变量；`kylin-env.sh` 幂等 source + 三行自检 + 非 source 明确报错；`kylin-deps.list` 按 A/B/C 阶段列种子包；`kylin-common.sh` 提供 §5.1 全部函数骨架（本任务只需 `log/fail/路径变量/check_no_system_writes/snapshot_baseline` 可用，BFS/解包函数在 T2 补全）。
- **验收点**：`bash tools/kylin-env.sh` 直接执行时退出 1 并提示需 source；`source` 后 `echo "$CMAKE_PREFIX_PATH"` 以 `.local-deps/root/usr` 开头；四个脚本静态扫描无 `sudo/apt install/dpkg -i/make install/cmake --install`。

### T2 — 依赖自举脚本：下载、解包、`.pc` 改写与阶段校验

- **优先级**：P0
- **前置依赖**：T1
- **涉及文件**：`tools/kylin-bootstrap.sh`（新增）、`tools/kylin-common.sh`（补 `resolve_closure/download_stage/unpack_all/rewrite_pc_files/fix_absolute_symlinks/verify_stage`）、`tools/kylin-deps.list`（补传递依赖说明与阶段注释）、`tools/kylin-env.sh`（补 pkg-config 三行自检的"未具备"分支）
- **实现要点**：严格按 §2.3 / §2.4 实现；阶段 A/B/C 独立 PASS/FAIL；`.pc` 改写幂等并记日志；绝对符号链接改写；断点重跑靠 `.deb` sha256 跳过。
- **验收点**：至少阶段 A 产出 `${XC_DEPS_USR}/bin/g++` 且 `${XC_DEPS_USR}/bin/g++ --version` 显示 12.2.0；阶段 B 产出本地 `cmake`；阶段 C 齐备时 `pkg-config --modversion Qt5Widgets mpv` 输出 5.15.19 / 0.32.0 且来自本地前缀；`bootstrap.log` 含每阶段 PASS/FAIL 与原因。

### T3 — CMake 双模式查找、降级保持与版本清单补齐

- **优先级**：P0
- **前置依赖**：T1（可与 T2 并行实现；验证需 T2 阶段 B）
- **涉及文件**：`cmake/Dependencies.cmake`（改）、`CMakeLists.txt`（改：仅补版本清单变量定义）、`cmake/VersionManifest.cmake.in`（改：补 FFmpeg/编译选项/提交号）、`cmake/Toolchain-x86_64.cmake`（仅注释，RUNPATH 两行不动）
- **实现要点**：按 §3.1 双模式查找与 LOCAL/SYSTEM/MISSING 日志；保留 §3.2 四个降级分支与 INTERFACE 目标；按 §3.3 补清单字段，`XC_SOURCE_REVISION` 默认 `v0.1-P0-MVP-baseline`；RUNPATH 三处一字不改。
- **验收点**：依赖齐备时 `cmake` 配置生成 core 与 GUI 目标；屏蔽前缀后仍能配置并生成 core-tests；`VersionManifest.txt` 含 Qt/libmpv/FFmpeg/编译选项/提交号五项；`readelf -d` 的 RUNPATH 为 `$ORIGIN/../lib`。

### T4 — 运行时入口装配：路径注入、XDG 缓存与平台回退

- **优先级**：P0
- **前置依赖**：T1
- **涉及文件**：`src/app/main.cpp`（**唯一允许的源码改动**）、`include/xinchuang/app/AppConfig.hpp`（仅补默认值注释）、`tools/kylin-env.sh`（补 `XC_FFPROBE/XC_FFMPEG/XC_CACHE_DIR/QT_QPA_PLATFORM_PLUGIN_PATH` 导出）、`tools/kylin-env.sh` 同目录新增 `tools/kylin-run.sh`（可选启动包装：设置 `QT_QPA_PLATFORM=xcb` 后 exec 可执行文件）
- **实现要点**：严格按 §4.2 / §4.3 在入口装配处读取 env 并赋给既有 `AppConfig` 字段；设置应用名使 `QStandardPaths` 落位；`xcb` 优先、`wayland` 次之并记录；**不改** `MpvPlayer.cpp:118-119` 与 `VideoSurface.cpp:15`。
- **验收点**：`XC_FFPROBE` 指向本地解包 ffprobe 时探测子进程实际调用该路径（可由 `bootstrap.log`/进程列表核对）；缓存目录为 `${XDG_CACHE_HOME:-$HOME/.cache}/xinchuang-local-player/proxy` 且自动创建；`QT_QPA_PLATFORM` 默认 `xcb`、可被外部覆盖；`src/app/PlaybackController.cpp` 与 `src/ui/**` sha256 与基线一致。

### T5 — 构建/回归脚本、适配说明与交付验证

- **优先级**：P0
- **前置依赖**：T1、T2、T3、T4
- **涉及文件**：`tools/kylin-build.sh`（新增）、`tools/kylin-verify.sh`（新增）、`tools/run_all_tests.sh`（可选改：先 source env）、`docs/kylin/KYLIN-ADAPTATION-NOTES.md`（新增：已验证/未验证逐条清单）、`build/kylin/verify-summary.txt`（运行期产物）
- **实现要点**：按 §5.4 / §5.5 实现；verify 逐项核对 A-01~A-06；断言总数从各测试程序输出聚合求和须为 257；未验证项逐条写明原因与 PRD 编号；禁止把跳过写成通过。
- **验收点**：干净 shell 中 `source kylin-env.sh && bash tools/kylin-build.sh && bash tools/kylin-verify.sh` 按说明可复现；`run_core_tests.sh` 输出「测试程序通过 12 个，失败 0 个」、断言 257；`test_qa_playback_controller` 连跑 5 次稳定；适配说明列出已验证/未验证清单且原因完整。

### 任务依赖图

```mermaid
graph LR
    T1[T1 基础设施: 本地前缀与隔离环境] --> T2[T2 依赖自举: 下载解包与 .pc 改写]
    T1 --> T3[T3 CMake 双模式查找与版本清单]
    T1 --> T4[T4 运行时入口装配: 路径/XDG/平台]
    T2 --> T5[T5 构建回归脚本与交付验证]
    T3 --> T5
    T4 --> T5
```

---

## 9. 依赖包列表

```text
【阶段 A — 编译器（解锁 257 断言）】
- g++ (= g++-12) 4:12.2.0-ok1k0.2        : 提供 cc1plus；替代缺失的系统 g++
- 传递依赖（由 apt-cache depends 闭包自动纳入）：
    g++-12, gcc-12, cpp-12, libstdc++-12-dev, libgcc-12-dev,
    libc6-dev, linux-libc-dev, binutils, libgcc-s1, libstdc++6 等

【阶段 B — 构建器（解锁 A-04 降级路径）】
- cmake 3.28.3-ok4k0.2                    : 顶层配置与 CTest
- 传递依赖：cmake-data, libarchive13, libcurl*, libexpat1, libjsoncpp*, librhash*, libuv1 等

【阶段 C — GUI（解锁 R-KL-P1-01/02）】
- qtbase5-dev 5.15.19+dfsg-1kylin0k0.39   : Qt5 Core/Gui/Widgets 头与 CMake 配置
- qtbase5-dev-tools                        : moc / rcc / uic（AUTOMOC 必需）
- qt5-qmake                                : qmake（find_package(Qt5) 依赖）
- libmpv-dev 0.32.0-4kylin6k18.6          : mpv/client.h、mpv.pc、libmpv.so
- libmpv1                                  : libmpv 运行库
- 传递依赖：libqt5core5a, libqt5gui5（含 xcb/wayland 平台插件）, libqt5widgets5,
    libxkbcommon-x11-0, libgl1, libavcodec*/libavformat*/libavutil*（供 libmpv 链接）等

【明确不引入】
- QML / Qt6 / GoogleTest / Catch2 / 第三方 JSON 库
- --enable-gpl / --enable-nonfree / 任何 GPL-only 组件
- apt-rdepends / apt-file（用 apt-cache depends + ldd 反查替代）
```

> 所有包只 `apt-get download` + `dpkg-deb -x`，**不安装**；版本以 §6 实测候选为准，工程师实施时若候选版本变化须更新 `tools/kylin-deps.list` 与适配说明。

---

## 10. 跨文件共享约定

1. **单一路径锚点**：所有脚本只从 `kylin-common.sh` 取 `XC_ROOT/XC_DEPS_ROOT/XC_DEPS_USR/XC_ARCH_LIB`，禁止各自拼死路径；`XC_ARCH_LIB` 由 `dpkg --print-architecture` 推导。
2. **env 只由 `kylin-env.sh` 导出**：其余脚本一律 `source` 它，不重复 `export PATH/...`；重复 source 必须幂等。
3. **失败语义统一**：`fail(msg)` 打印 `[kylin:<脚本名>] ERROR: msg` 并返回非零；阶段失败写 `bootstrap.log`；禁止 `exit 0` 掩盖失败。
4. **日志与结论分离**：`bootstrap.log` 记客观过程；`verify-summary.txt` 与 `KYLIN-ADAPTATION-NOTES.md` 记结论；二者都不得把"跳过"写成"通过"。
5. **业务源码零改动基线**：改动前生成 `baseline.sha256`，`kylin-verify.sh` 比对；唯一豁免文件为 `src/app/main.cpp` 与 `include/xinchuang/app/AppConfig.hpp`（注释），须在适配说明中列出改动 diff。
6. **版本清单单一来源**：五项字段全部由 `cmake/VersionManifest.cmake.in` 产出，脚本只提供 `-D` 变量，不另写第二份清单。
7. **RUNPATH 唯一值**：全工程只允许 `$ORIGIN/../lib`；任何脚本/Cmake 改动不得引入第二种 RUNPATH 值。
8. **进程工具路径**：`XC_FFPROBE/XC_FFMPEG` 由 env 注入，入口装配只赋给 `AppConfig`；不得在 `src/probe`、`src/repair` 内改默认路径。
9. **Qt 平台回退**：`QT_QPA_PLATFORM` 默认 `xcb`，允许外部覆盖；选 `wayland` 时必须在适配说明标注"mpv wid 嵌入未验证"。
10. **编码**：新增脚本与文档 UTF-8，注释与用户可见文本简体中文；shell 脚本统一 `#!/usr/bin/env bash` + `set -euo pipefail`（bootstrap 的阶段容错分支显式 `||` 捕获，不被 set -e 误杀）。

---

## 11. 待明确事项（保守假设，不阻塞实施）

1. **apt 源与下载权限**（PRD 假设 A）：本设计假设无 root 下 `apt-get download` 可用；已核验 `apt-get`/`dpkg-deb` 存在。若被限，退化为手工获取 `.deb` 并记录来源 URL / 校验和，该情形写入适配说明。
2. **提交号来源**：工作副本当前**非 git 仓库**（已核验），默认 `XC_SOURCE_REVISION=v0.1-P0-MVP-baseline`；若工程师拿到带 `.git` 的副本，`kylin-build.sh` 自动改用 `git rev-parse --short HEAD`。需 team-lead 确认基线标识文本。
3. **阶段 C 库兼容性**（PRD 假设 B）：解包 libmpv 0.32.0 / Qt 5.15.19 与源码 API 兼容性未经实机验证；若链接/API 失败，按 PRD §5.2 降级验收，GUI 项进未验证清单。
4. **X11 兼容层可用性**（PRD 假设 C）：实测 `DISPLAY=:0` 且会话为 Wayland；`xcb` 插件能否实际出首帧需 GUI 验证阶段确认；两者皆不可用则窗口嵌入记为未验证。
5. **FFmpeg/版本清单取值命令**：`ffmpeg -version` 首行与 `-buildconf` 输出格式随版本变化，`kylin-build.sh` 用正则提取并保留原文到适配说明；若提取失败留 `unknown` 并标注，不伪造版本。
6. **QA 6 个测试与 CTest 的关系**：CTest 当前只注册 6 个工程师测试；A-01 的 12/257 以 `run_core_tests.sh` 为准。是否需要把 QA 6 个测试也注册进 CTest 属可选增强，本设计不做（避免改动 `tests/CMakeLists.txt` 越界）。
7. **真实样本与授权边界**：P1-03 样本回归与 P2-01 授权核对为 PRD 明确的阻断/跳过项，本设计不提供样本、不处理授权文本，仅记录为未验证项。

---

## 12. 与 PRD 验收项的对应速查

| PRD 验收 | 本设计落点 |
|---|---|
| A-01 12 程序 / 257 断言 | 阶段 A g++ + `kylin-env.sh` 导出 CXX + `run_core_tests.sh` 原样复用 + `kylin-verify.sh` 聚合断言数 |
| A-02 无 root 可执行、跳过有原因 | `.local-deps` 全在工作副本；bootstrap 分阶段 PASS/FAIL；脚本静态扫描无 root 写入 |
| A-03 env 可复现、不写系统 | `kylin-env.sh` 幂等 source + 三行自检 + 来源前缀比对 |
| A-04 齐备产 core/GUI，缺失产 core-tests，RUNPATH 不变 | `Dependencies.cmake` 双模式 + 既有 INTERFACE 降级 + RUNPATH 三处不动 + verify 校验 |
| A-05 版本清单五项 | `VersionManifest.cmake.in` 补 FFmpeg/编译选项/提交号 + `-D` 变量注入 |
| A-06 已验证/未验证清单 | `kylin-verify.sh` 生成 `KYLIN-ADAPTATION-NOTES.md`，未验证项逐条写明原因 |
