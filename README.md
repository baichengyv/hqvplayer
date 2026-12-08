# HQvPlayer

面向银河麒麟 V11（Kylin Linux Desktop V11, x86_64）的**本地视频播放器**。基于 C++17 + Qt 5 Widgets + libmpv，UI 采用 PotPlayer / 快播式简洁深色风格。

> 本机成果：从 macOS 开发基线增量移植到银河麒麟，已完成依赖自举、GUI 构建、UI 重做与自包含 `.deb` 打包。核心回归测试 **12 个程序 / 257 断言全绿**。

## 功能范围（P0）

- 本地播放列表：多文件打开、拖拽入列、双击播放、扩展筛选
- mpv 播放内核：播放/暂停、seek、音量、窗口嵌入（`wid`）
- 轻量探测：ffprobe/ffmpeg 子进程识别格式与编码信息
- 参数预设：按格式覆盖播放参数
- 全自动后台修复：畸形录像走代理链路自动修复
- LRU 缓存：代理结果本地缓存，遵循 XDG 缓存目录
- Qt Widgets 界面：左侧视频 + 悬浮控制条、右侧播放列表（可拖动分隔条）
- 交付：无需 root 的构建/回归脚本与可安装 `.deb`

明确排除：实时流、多画面、DRM、专有格式。

## 环境要求

- 银河麒麟桌面 V11 x86_64（其他 glibc 发行版可类比，未实机验证）
- 系统已装 `ffmpeg` / `ffprobe`（提供探测与修复子进程）
- **无需 root**：所有依赖通过 `apt-get download` + `dpkg-deb -x` 解包到工作副本内的 `.local-deps/root/usr`，再用环境变量隔离使用

## 快速开始

```bash
cd xinchuang-local-player

# 1) 自举依赖（download + 解包，无 sudo；A/B/C 三阶段）
bash tools/kylin-bootstrap.sh

# 2) 载入环境变量（每次新终端先 source）
source tools/kylin-env.sh

# 3) 核心回归测试（12 程序 / 257 断言）
bash tools/run_core_tests.sh

# 4) 构建 GUI 可执行文件
bash tools/kylin-build.sh

# 5) 启动播放器（xcb 平台，兼容 mpv wid 嵌入）
bash tools/kylin-run.sh

# 6) 打包自包含 .deb（产物在 build/package/）
bash tools/kylin-package.sh

# 7) 完整验证（含降级路径、版本清单、黑名单校验）
bash tools/kylin-verify.sh
```

## 安装

```bash
sudo dpkg -i hqvplayer_0.2.4_amd64.deb
hqvplayer                      # 命令行启动，或在应用菜单点 HQvPlayer
```

`.deb` 自带 Qt / libmpv / FFmpeg 共享库与 xcb 平台插件，安装目录 `/opt/hqvplayer`，启动脚本位于 `/usr/bin/hqvplayer`，已预设库路径与 `LC_NUMERIC=C`。

## 使用提示

- 点控制条「打开」按钮选择本地视频（mp4 / mkv / avi / ts / flv / webm 等）
- 或把视频文件拖进右侧播放列表，双击播放
- 缓存目录：`~/.cache/hqvplayer/proxy`

## 文档索引

| 文档 | 说明 |
|---|---|
| `docs/product/PRD-MVP.md` | 原始 P0 产品需求 |
| `docs/product/PRD-KYLIN-INCREMENT.md` | 银河麒麟移植增量 PRD |
| `docs/architecture/IMPLEMENTATION-DESIGN.md` | 原始实现设计 |
| `docs/architecture/IMPLEMENTATION-DESIGN-KYLIN.md` | 麒麟移植增量设计与任务分解 |
| `docs/architecture/ADR-001` ~ `ADR-005` | 架构决策记录（播放内核、兼容策略、依赖打包、范围边界、本地依赖前缀） |
| `docs/qa/QA-REPORT.md` | macOS 基线 QA 报告 |
| `docs/qa/QA-REPORT-KYLIN.md` | 麒麟环境独立回归 QA 报告 |
| `docs/kylin/KYLIN-ADAPTATION-NOTES.md` | 麒麟适配已验证 / 未验证逐条清单 |

## 已知限制

- GUI 播放画质、首帧时间、seek 与音画偏差需在有授权样片的桌面环境实测（本仓库构建环境无样片）。
- 授权边界（FFmpeg / libmpv 的 LGPL/GPL 与 Qt 授权模式）在正式分发前需书面核对。
- ARM64 / LoongArch 仅提供交叉工具链配置，未做实机验证。

## 许可

业务源码延续原项目授权约定；第三方依赖（Qt5 / libmpv / FFmpeg）各自遵循其上游许可，正式分发前请完成授权边界核对。
