# 银河麒麟 V11 适配说明

> 由 `bash tools/kylin-verify.sh` 于 2026-12-14 20:54:16 自动生成；结论以本报告与 `build/kylin/verify-summary.txt` 为准。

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
| XC_CACHE_DIR | `/home/pompeii/.cache/hqvplayer/proxy` |
| QT_QPA_PLATFORM | `xcb`（默认 xcb，允许外部覆盖） |
| 提交号 | `cbb9e3b`（git rev-parse --short HEAD（检测到 .git）） |

## 源码改动边界

业务算法零改动（`src/core/**`、`src/probe/**`、`src/repair/**` 未触碰）；0.5.2 的改动集中在 `src/ui/MainWindow.cpp`、`include/xinchuang/ui/MainWindow.hpp`（窗口级拖放：`setAcceptDrops` + dragEnter/dragMove/dragLeave/drop）、`src/ui/VideoSurface.cpp`、`include/xinchuang/ui/VideoSurface.hpp`（拖入提示层 + 视频区自身作为拖放落点并转发）、`src/ui/PlaylistWidget.cpp`、`include/xinchuang/ui/PlaylistWidget.hpp`（拖放统一交给主窗口处理），以及版本号、打包脚本、自测工具与文档，用于修复「把视频拖到窗口里不能播放」的缺陷（详见 `docs/qa/QA-REPORT-KYLIN-V0.5.2-DND.md`）；0.5.1 的 `.dav` 识别注册与 0.5.0 的软件渲染改造说明见 `docs/architecture/`。黑名单 239 项 sha256 与本轮重建后的基线比对见摘要。

## 降级说明

`build/kylin/build-fallback.txt` 为历史降级构建记录（阶段 C 本地 mpv/Qt 头文件与早期源码 API 不一致时生成）。0.5.1 已完成正常 GUI 构建，构建日志见 `build/kylin/build-full.log`，安装包见 `build/package/hqvplayer_0.5.2_amd64.deb`。

## 已验证清单

| 验收编号 | 结论 |
|---|---|
| A-02 | 交付脚本静态扫描无提权/系统级安装模式 |
| 边界 | 黑名单 239 项业务源码/文档与本轮重建后的基线一致（main.cpp 与 AppConfig.hpp 注释为豁免项） |
| A-01 | 测试程序通过 12 个、失败 0 个；断言合计 257（12 个套件）；退出码 0 |
| A-01 | test_qa_playback_controller 连续 5 次运行全部退出码 0 |
| A-04 | 屏蔽本地前缀后 CMake 仍配置成功并生成 core-tests，xc_core 构建通过 |
| A-04 | GUI 可执行文件 RUNPATH= 0x000000000000001d (RUNPATH)            Library runpath: [$ORIGIN/../lib:] |
| A-04 | ldd 未出现系统 mpv/vlc/ffmpeg 共享库 |
| R-KL-P1-01 | GUI 以 xcb 平台启动未崩溃（退出码 124，124 表示事件循环超时） |
| R-KL-P1-02 | 本地前缀已解包 xcb 平台插件，QT_QPA_PLATFORM 默认 xcb 且可外部覆盖 |
| A-05 | 版本清单包含 Qt5/libmpv/FFmpeg/编译选项/提交号五项 |
| R-KL-P0-03 | 入口装配已静态核对：env → AppConfig 路径注入、XDG 缓存目录 mkpath、应用名设置 |
| R-KL-P0-01 | bootstrap 阶段 A PASS |
| A-04 降级路径 | bootstrap 阶段 B PASS |
| R-KL-P0-01（阶段C依赖） | bootstrap 阶段 C PASS |

## 未验证清单（逐条写明原因）

| 验收编号 | 项 | 原因 |
|---|---|---|
| R-KL-P0-03 | mpv wid 窗口嵌入与首帧/seek 实测 | 0.5.0 起改由 Qt 光栅软件渲染（mpv vo=null 只走时钟与音频），wid 嵌入已被新架构取代，不再适用（PRD R-KL-P0-03） |
| R-KL-P0-03 | XDG 缓存目录运行时创建 | main.cpp 的 QDir().mkpath() 已静态核对，目录落位在容器实测中由代理缓存路径间接印证，未单列断言（PRD R-KL-P0-03） |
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
