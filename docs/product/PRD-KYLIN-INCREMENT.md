# PRD-KYLIN-INCREMENT：信创平台本地视频播放器 · 银河麒麟移植增量

## 1. 文档信息

| 项 | 内容 |
|---|---|
| 文档语言 | 简体中文 |
| 增量版本 | v0.2-kylin（增量 PRD，基于 v0.1 P0 MVP） |
| 基线 | 在 macOS（Apple clang 15）上完成的 P0 MVP 全部源码与测试；QA 通过，12 个测试程序 / 257 断言全绿，未发现源码 Bug |
| 目标环境 | 银河麒麟桌面操作系统 V11（Kylin Linux Desktop V11），x86_64 |
| 项目名 | `xinchuang_local_player`（安装前缀 `/opt/xinchuang-local-player/`） |
| 变更性质 | 增量移植与交付验证，**不新增业务功能**，业务范围保持 R-P0-01 ~ R-P0-08 |
| 上游文档 | `docs/product/PRD-MVP.md`、`docs/architecture/IMPLEMENTATION-DESIGN.md`、`docs/qa/QA-REPORT.md`、`docs/architecture/ADR-001` ~ `ADR-004` |

### 用户原话与解读

> 「这是 mac 的成果，现在转到银河麒麟系统了你继续。」

解读：上一轮在 macOS 开发机上完成 P0 MVP 源码与测试；现迁移到银河麒麟 V11，本轮继续完成依赖适配、构建验证、测试回归并交付可运行成果。macOS 仅为开发机，目标平台本就是 Linux 信创桌面。

---

## 2. 增量目标

1. **工具链可自举**：在无 root 条件下建立本地隔离工具链（g++ / cmake / Qt5 / libmpv），使源码在麒麟上具备编译条件。
2. **测试全量回归**：原 12 个测试程序、257 断言在麒麟上原样跑通且全绿，确认跨平台核心逻辑一致。
3. **成果可交付**：在依赖允许范围内尽可能完成 GUI 可执行文件构建与运行验证，产出无需 root 可复现的构建/测试脚本、版本清单与麒麟适配说明。

三目标正交：①解决“能不能编”，②解决“逻辑对不对”，③解决“能不能交付/跑起来”。非目标见 §4.4。

---

## 3. 用户故事

1. 作为交付工程师，我想在银河麒麟 V11 无 root 环境下用本地隔离工具链编译并跑通测试，以便把上一轮 macOS 的验收结论平移到目标机。
2. 作为交付工程师，我想把原 12 个测试程序、257 个断言在麒麟上原样重跑一遍并全绿，以便确认核心逻辑跨平台行为一致。
3. 作为现场运维，我想在麒麟桌面（Wayland/X11 会话）启动播放器打开一段本地录像并正常 seek，以便确认 GUI 与播放链路可用。
4. 作为交付工程师，我想拿到一套无需 root、环境变量可复现的构建/测试脚本和版本清单，以便在内网麒麟机上重复构建与定位问题。
5. 作为系统管理员，我想看到明确的「已验证 / 未验证」清单，以便在外部依赖受限时清楚知道本轮交付边界与后续补验项。

---

## 4. 增量需求池

优先级定义：**P0** = 本轮必须完成方可交付；**P1** = 依赖齐备时应完成；**P2** = 有余力可尝试，不作对外承诺。

### 4.1 P0 —— 本轮必须

| 编号 | 需求 | 验收要点 |
|---|---|---|
| R-KL-P0-01 | **本地工具链自举**：无 root 下获取 g++ / cmake / Qt5 / libmpv。通过 `apt-get download` + `dpkg-deb -x` 解包到本地前缀，用 PATH / CMAKE_PREFIX_PATH / PKG_CONFIG_PATH / CPLUS_INCLUDE_PATH / LIBRARY_PATH 等环境变量隔离使用；不写系统目录 | 所有依赖落在工作副本内本地前缀；提供一键环境变量脚本；`g++ --version`、`cmake --version`、`pkg-config --modversion Qt5Widgets libmpv` 可解析到本地版本；全程无需 sudo |
| R-KL-P0-02 | **构建配置适配**：CMake 在本地前缀下正确查找 Qt5 Widgets 与 libmpv；保持 RUNPATH `$ORIGIN/../lib`；可选依赖（Qt5/libmpv）缺失时降级为仅构建纯逻辑测试目标，不得因 `find_package` 失败导致整个配置崩溃 | 依赖齐备时能生成 core 与 GUI 目标；依赖缺失时仍能配置成功并产出 core-tests；RUNPATH 保持 `$ORIGIN/../lib`；不读取系统安装的 mpv/vlc/ffmpeg 共享库 |
| R-KL-P0-03 | **银河麒麟运行时适配**：Wayland/X11 会话下窗口句柄（winId）嵌入 mpv、ffmpeg/ffprobe 可执行文件路径注入、XDG 缓存目录落位（`~/.cache/xinchuang-local-player/proxy` 或 XDG 等价） | 有 GUI 验证条件时视频窗口可嵌入并出首帧；ffprobe/ffmpeg 路径可由 `AppConfig` 指向本地解包二进制；缓存目录遵循 XDG；不新增模态交互 |
| R-KL-P0-04 | **原测试全量回归**：在麒麟上用本地 g++ 重编并重跑全部 12 个测试程序（工程师 6 + QA 6）、257 个断言 | `run_core_tests.sh` 输出「测试程序通过 12 个，失败 0 个」，退出码 0；断言总数 257、失败 0；`test_qa_playback_controller` 连续 5 次稳定运行 |
| R-KL-P0-05 | **交付物**：构建/测试脚本（本地前缀环境变量、构建、回归三合一或分体）、版本清单（Qt / libmpv / FFmpeg / 编译选项 / 提交号）、麒麟适配说明文档 | 脚本在干净 shell 中按说明可复现、无需 root；版本清单字段与 `cmake/VersionManifest.cmake.in` 一致；适配说明记录已验证项与未验证项 |

### 4.2 P1 —— 依赖齐备时应完成

| 编号 | 需求 | 验收要点 |
|---|---|---|
| R-KL-P1-01 | **GUI 可执行文件构建与运行验证**：产出 `xinchuang-local-player` 可执行文件，在麒麟桌面启动并打开本地样片 | 可执行文件产出；`ldd` 不出现系统 mpv/vlc/ffmpeg 共享库；启动后状态栏可显示「播放中」等非阻塞提示 |
| R-KL-P1-02 | **Qt 平台插件适配**：确认麒麟 Wayland 会话下 Qt 5 xcb / wayland 平台插件可用，必要时在脚本中显式设置 `QT_QPA_PLATFORM` | GUI 能在当前会话启动；若 Wayland 不可用可回退 X11 兼容层并有明确记录 |
| R-KL-P1-03 | **真实样本冒烟**（仅在样本到位时）：用少量本地开放格式 / 监控导出录像做打开、首帧、seek 冒烟 | 有样本才执行；结果与样本清单记录；无样本则明确跳过，不伪造结论 |

### 4.3 P2 —— 有余力可尝试

| 编号 | 需求 |
|---|---|
| R-KL-P2-01 | 授权边界书面核对：按实际编译选项核对 FFmpeg / libmpv 的 LGPL/GPL 边界，形成记录（打包前阻断，详见 §7） |
| R-KL-P2-02 | 离线 .deb 打包骨架在本机的配置级验证（仅验证配置可读，不做系统级安装） |

### 4.4 明确非目标（本轮不做）

| 项 | 说明 |
|---|---|
| 不改业务算法 | 不改动播放、探测、修复、缓存等 `src/`、`include/` 中既有业务逻辑（移植仅改构建/运行时适配；若必须改源码须单独评审） |
| 不新增业务功能 | 范围严格保持 R-P0-01 ~ R-P0-08；实时流、多画面、DRM、专有格式等排除项不变（ADR-004） |
| 不做其他架构实机验证 | 不做 ARM64 / LoongArch 实机验证；相应 toolchain 文件保持空占位 |
| 不做 .deb 系统级安装 | 无 root、不写 `/opt`、不注册系统服务；交付为工作副本内可运行产物 |
| 不引入 GPL-only 组件 | 不启用 `--enable-gpl` / `--enable-nonfree`；不引入 QML/Qt6、第三方测试框架/JSON 库 |

---

## 5. 验收标准

### 5.1 主验收（全部满足即通过）

| 编号 | 可量化标准 |
|---|---|
| A-01 | 12 个测试程序全部通过、失败 0；断言总数 257、失败 0；`run_core_tests.sh` 退出码 0 |
| A-02 | `run_core_tests.sh` 与 `run_all_tests.sh` 在麒麟上无需 root 即可执行；缺失依赖时打印明确跳过原因而非静默失败 |
| A-03 | 本地工具链环境变量可复现：按交付脚本设置后，`g++`、`cmake`、`pkg-config` 解析到本地前缀版本，且不写系统目录 |
| A-04 | CMake 在依赖齐备时产出 core 与 GUI 构建目标；依赖缺失时仍能产出 core-tests；RUNPATH 为 `$ORIGIN/../lib` |
| A-05 | 版本清单包含 Qt / libmpv / FFmpeg / 编译选项 / 提交号五项，与实际使用版本一致 |
| A-06 | 麒麟适配说明文档列出「已验证 / 未验证」清单，未验证项逐条写明原因 |

### 5.2 降级验收（外部依赖确实无法全部具备时）

若 Qt5 / libmpv 开发包经无 root 解包仍无法完成 GUI 链接，允许以以下组合作为本轮**降级验收**，但必须同时满足：

1. 纯逻辑与集成测试 257 断言全绿（A-01）；
2. 构建配置对“依赖缺失”的降级路径通过验证（A-04 后半）；
3. 所有未具备/未验证项（GUI 构建、窗口嵌入、首帧、seek、音画偏差、真实样本回归、.deb 产物）逐条写入 A-06 清单并标注原因；
4. 交付脚本与版本清单齐备（A-03、A-05）。

> 降级验收只对“依赖客观上无法具备”的情形生效；不得以跳过验证替代应做而未做的适配工作。

---

## 6. 环境约束与假设

### 6.1 实测环境事实（本轮银河麒麟）

| 项 | 事实 |
|---|---|
| 系统 | 银河麒麟桌面操作系统 V11（Kylin Linux Desktop V11）；`/etc/os-release`：`ID=kylin`、`VERSION_ID=v11`、`ID_LIKE=openKylin` |
| 架构 | x86_64 |
| 用户与权限 | `pompeii`（uid 1000），**无 sudo**；`/etc/sudo.conf` 属主异常且 no-new-privileges 阻止提权；无法系统级 `apt install` |
| 已存在 | `gcc`、`make`、`pkg-config`、`ffmpeg`、`ffprobe`、glib-2.0；`DISPLAY=:0`、`WAYLAND_DISPLAY=wayland-0`、`XDG_SESSION_TYPE=wayland`（Wayland 会话，X11 兼容层可能存在） |
| 缺失 | `g++`（gcc 存在但 `cc1plus` 缺失，无法编译 C++）、`cmake`、`ctest`、`ninja`、`qmake`、Qt5 开发包、libmpv 开发包 |
| 可用 apt 候选 | `g++ 4:12.2.0-ok1k0.2`、`cmake 3.28.3-ok4k0.2`、`qtbase5-dev 5.15.19+dfsg-1kylin0k0.39`、`libmpv-dev 0.32.0-4kylin6k18.6`（Kylin 源可用） |
| 可行路径 | `apt-get download <pkg>` + `dpkg-deb -x` 解包到本地前缀，经 PATH / CMAKE_PREFIX_PATH / PKG_CONFIG_PATH / CPLUS_INCLUDE_PATH / LIBRARY_PATH 使用；**可行性由工程阶段验证，本 PRD 不预设必然成功** |

### 6.2 已定假设（主理人已定，直接生效，不再回问）

1. 产品标识与安装路径沿用基线：`xinchuang-local-player`，RUNPATH 固定 `$ORIGIN/../lib`；本轮不实际写入 `/opt`。
2. 缓存配额固定 2 GB 硬上限；代理切换回退容忍 ≤ 3 秒；裸流默认帧率 25。
3. ffmpeg/ffprobe 路径由 `AppConfig` 注入，允许指向本地解包二进制或桩实现。
4. 授权边界为打包前阻断项，本轮不默认启用 GPL-only 组件、不处理授权文本。
5. macOS 仅为开发机，交付目标始终为 Linux 信创桌面；本轮不回退到 macOS 交付。

### 6.3 保守假设（信息缺口处标注，由工程阶段验证）

- **假设 A**：Kylin 源在无 root 下允许 `apt-get download`（仅下载、不安装）；若被限，则退化为手工获取 `.deb`，需记录来源。
- **假设 B**：解包的 libmpv-dev 0.32.0 与 Qt 5.15.19 能与现有源码 API 兼容；若 ABI/API 不匹配，按降级验收处理并记录。
- **假设 C**：Wayland 会话下存在可用 X11 兼容层，必要时以 `QT_QPA_PLATFORM=xcb` 回退；若两者皆不可用，GUI 验证记为未验证项。

---

## 7. 待确认问题（仅阻断项，不阻塞本轮推进）

| # | 问题 | 影响范围 | 本轮处理 |
|---|---|---|---|
| 1 | 授权边界：FFmpeg / libmpv 实际编译选项的 LGPL/GPL 边界与 Qt 授权模式书面核对 | 阻断正式 .deb 分发，不阻断本轮构建/测试 | 记录为 P2-01；首个正式包产出前必须完成（ADR-001/003） |
| 2 | 真实样本来源：20 个坏样本与格式矩阵的样本授权、保管与获取方式 | 阻断真实样本回归，不阻断 257 断言回归 | 无样本则按 P1-03 明确跳过，不伪造结论 |

> 除以上两项外，其余细节（ffprobe 采样参数、代理预估系数、关键帧来源、高 DPI/主题等）沿用基线默认值或本 PRD §6 假设，不在本轮回问。
