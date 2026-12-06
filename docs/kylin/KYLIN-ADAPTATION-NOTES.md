# 银河麒麟 V11 适配说明

> 由 `bash tools/kylin-verify.sh` 于 2026-12-06 17:26:19 自动生成；结论以本报告与 `build/kylin/verify-summary.txt` 为准。

## 环境与取值

| 项 | 实际值 |
|---|---|
| 系统 | 银河麒麟桌面操作系统 V11（x86_64） |
| 本地依赖前缀 | `/home/pompeii/WorkBuddy/2026-12-05-21-59-50/xinchuang-local-player/.local-deps/root/usr` |
| multiarch 目录 | `lib/x86_64-linux-gnu` |
| Qt5 | `5.15.19` |
| libmpv | `1.107.0` |
| FFmpeg | `ffmpeg version 6.1.1-ok7k1.2 Copyright (c) 2000-2023 the FFmpeg developers` |
| XC_FFPROBE | `/usr/bin/ffprobe` |
| XC_FFMPEG | `/usr/bin/ffmpeg` |
| XC_CACHE_DIR | `/home/pompeii/.cache/xinchuang-local-player/proxy` |
| QT_QPA_PLATFORM | `xcb`（默认 xcb，允许外部覆盖） |
| 提交号 | `v0.1-P0-MVP-baseline`（默认基线标识（工作副本非 git 仓库）） |

## 源码改动边界

业务算法零改动；唯一入口装配源码改动为 `src/app/main.cpp`（读取 `XC_FFPROBE`/`XC_FFMPEG`/`XC_CACHE_DIR` 赋给既有 `AppConfig` 字段、设置应用名、`QDir().mkpath()` 建缓存目录），不含任何播放/探测/修复/缓存算法变更；`include/xinchuang/app/AppConfig.hpp` 仅补字段注释。黑名单 62 项 sha256 与改动前基线比对见摘要。

## 降级说明

阶段 C 依赖已解包，但本地 mpv 1.107.0 / Qt 5.15.19 头文件与基线源码 API 不一致（如 `MPV_EVENT_ERROR` 缺失、`const void*` 到 `void*` 不再隐式转换、`QVariant` 传递包含差异）。按 PRD §5.2 通过 CMake 开关回退到既有 INTERFACE 分支，未修改 `src/player/**`、`src/ui/**` 等黑名单源码；失败摘录见 `build/kylin/build-fallback.txt`。

## 已验证清单

| 验收编号 | 结论 |
|---|---|
| A-02 | 交付脚本静态扫描无提权/系统级安装模式 |
| 边界 | 黑名单 62 项业务源码/文档与改动前基线一致（main.cpp 与 AppConfig.hpp 注释为豁免项） |
| A-01 | 测试程序通过 12 个、失败 0 个；断言合计 257（12 个套件）；退出码 0 |
| A-01 | test_qa_playback_controller 连续 5 次运行全部退出码 0 |
| A-04 | 屏蔽本地前缀后 CMake 仍配置成功并生成 core-tests，xc_core 构建通过 |
| R-KL-P1-02 | 本地前缀已解包 xcb 平台插件，QT_QPA_PLATFORM 默认 xcb 且可外部覆盖 |
| A-05 | 版本清单包含 Qt5/libmpv/FFmpeg/编译选项/提交号五项 |
| R-KL-P0-03 | 入口装配已静态核对：env → AppConfig 路径注入、XDG 缓存目录 mkpath、应用名设置 |
| R-KL-P0-01 | bootstrap 阶段 A PASS |
| A-04 降级路径 | bootstrap 阶段 B PASS |
| R-KL-P0-01（阶段C依赖） | bootstrap 阶段 C PASS |

## 未验证清单（逐条写明原因）

| 验收编号 | 项 | 原因 |
|---|---|---|
| R-KL-P1-01 | GUI 可执行文件构建 | 本地 mpv/Qt 头文件与基线源码不兼容，CMake 回退 INTERFACE 降级，未产出 GUI；原因见 build/kylin/build-fallback.txt（PRD §5.2） |
| R-KL-P0-03 | mpv wid 窗口嵌入与首帧/seek 实测 | 无真实样片与 GUI 实测条件，xcb 配置已就位但未验证 XID 嵌入（PRD R-KL-P0-03） |
| R-KL-P0-03 | XDG 缓存目录运行时创建 | main.cpp 的 QDir().mkpath() 已静态核对，但 GUI 未构建、入口未运行，未实测目录落位（PRD R-KL-P0-03） |
| R-KL-P1-03 | 真实样本冒烟回归 | 工作副本未提供授权样片，按 PRD 明确跳过（PRD R-KL-P1-03） |
| R-KL-P2-01 | FFmpeg/libmpv 授权边界书面核对 | 打包前阻断项，本轮不处理授权文本（PRD R-KL-P2-01） |
| R-KL-P2-02 | .deb 离线打包骨架实机验证 | 本轮仅配置级保留，未做系统级安装（PRD R-KL-P2-02） |
| P2-其他架构 | ARM64 / LoongArch 实机验证 | 本轮仅 x86_64，toolchain 保持空占位（PRD §4.4） |

## 复现步骤

```bash
bash tools/kylin-bootstrap.sh
source tools/kylin-env.sh
bash tools/kylin-build.sh
bash tools/kylin-verify.sh
```
