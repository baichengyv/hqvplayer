# QA 报告：HQvPlayer 0.3.0 音乐 / 歌词 / 抽帧功能增量

> 版本：0.3.0（由 0.2.4 迭代，属新功能 minor 升级）
> 日期：2026-12-08　|　构建工具链：Ubuntu 18.04 bionic GCC 7.3 / Qt 5.9.5 / libmpv 0.27.2 / FFmpeg 3.4.2
> 产物：`build/package/hqvplayer_0.3.0_amd64.deb`（44,925,748 字节）
> SHA256：`76d34ab1835f970ac288117298e98baf0086c4e7f3c78f074f190668b85cdc67`

---

## 0. 0.3.1 文本修订（追加记录）

按用户要求，从产品简介中移除"PotPlayer / 快播"字样，改为中性的"简洁深色风格"描述。属纯文案修订（patch +1，0.3.0 → 0.3.1），不改任何播放逻辑与二进制行为：

| 位置 | 修订前 | 修订后 |
|---|---|---|
| `README.md` 首段 | UI 采用 PotPlayer / 快播式简洁深色风格 | UI 采用简洁深色风格 |
| `tools/kylin-package.sh` 桌面入口 `Comment` | 本地视频播放器（PotPlayer / 快播简洁风格） | 本地视频 / 音乐播放器（简洁深色风格） |
| `tools/kylin-package.sh` `Comment[en_US]` | Local video player | Local video and music player |
| `tools/kylin-package.sh` control `Description` | …PotPlayer / 快播简洁深色风格 | …简洁深色风格（并补入音频/歌词/抽帧能力） |
| `include/xinchuang/ui/PlayerControlBar.hpp` 注释 | 简洁控制条（PotPlayer / 快播风格） | 简洁控制条（简洁深色风格） |

保留项：`docs/architecture/ADR-004-范围边界.md` 中对"快播"的历史背景叙述属架构决策记录（说明为何排除 QVOD/P4P 实时流），不作为产品简介，予以保留。

**0.3.1 回归结果**：核心 12 程序 / 257 断言全绿；全包 104 个 ELF，GLIBC 上限仍为 **2.27**（V10 SP1 兼容保持），ldd 缺失 0；包内文本零 `PotPlayer` / `快播` 残留。
产物：`build/package/hqvplayer_0.3.1_amd64.deb`，44,911,572 字节，SHA256 `8a5c316f18df34d38f0b1b392efe7b75da341c493c1a25595148f2160a83dd32`。

---

## 1. 本次功能范围

| # | 需求 | 实现落点 | 结果 |
|---|---|---|---|
| 1 | 音乐播放（常用音频文件） | 新增 `core/MediaTypes.hpp` 扩展名识别；`PlaybackController::openAudioFile()` 轻量入口；UI 文件对话框/目录浏览/中央按钮扩展 | ✅ |
| 2 | 本地 LRC 歌词 | 新增 `core/LrcParser`（多时间标签 / offset / 毫秒）；新增 `ui/LyricsWidget` 同步高亮；MainWindow 同名 `.lrc` 自动加载 | ✅ |
| 3 | 设为默认音乐软件 | 首次启动询问文案扩展为“视频和音乐”；新增 `maybeAskDefaultMusicPlayer()` 设置音频 MIME；desktop 入口 MimeType 增补音频类型 | ✅ |
| 4 | 视频抽帧（单帧 + 批量） | 新增 `frame/FrameExtractor`（包内 ffmpeg 子进程）；控制条“▣ 截图”/“▤ 批量”按钮；输出 PNG，默认 `~/Pictures/HQvPlayer/frames`，可用 `XC_FRAME_DIR` 覆盖 | ✅ |

### 设计要点
- **核心算法零改动**：`src/core/{ProgressMapper,FileFingerprint,LruProxyCache,RepairPolicy,ProfileRules,MediaProfile}`、`src/probe/**`、`src/repair/**`、`src/player/**` 的算法逻辑未改。新功能以新增文件 + UI 装配层改动实现。
- **音频轻量路径**：纯音频经 ffprobe 探测后 `hasIndex=false` 会命中“索引损坏”规则触发无谓重封装；`openAudioFile()` 直接以默认预设调用 mpv 播放，跳过探测与后台代理，避免无声/误修复。
- **歌词编码兼容**：`.lrc` 先按 UTF-8 解码，含替换字符时回退本地编码（GBK）；同名匹配大小写 `.lrc` / `.LRC`。
- **抽帧隔离**：复用包内 ffmpeg（离网可用），不引入新解码器；批量用帧数上限反推时长防止一次导出过多。

---

## 2. 验证结果

| # | 验证项 | 实测 | 判定 |
|---|---|---|---|
| 1 | 权威核心回归 `tools/run_core_tests.sh` | 12 程序 / 257 断言 / 0 失败（V11 工具链） | ✅ |
| 2 | GUI 全量构建（compat227 工具链） | EXIT=0，GUI `bin/hqvplayer` 1,085,584 字节 | ✅ |
| 3 | 版本一致性 | CMake 0.3.0 / PKG_VERSION 0.3.0 / control 0.3.0 / VersionManifest 0.3.0 / README 0.3.0 / 产物文件名 0.3.0 | ✅ |
| 4 | 全包 ELF 数量与 GLIBC 上限 | 104 个 ELF，最高 **GLIBC_2.27**，>2.27 违规 0 | ✅ |
| 5 | ldd 动态库闭包 | 104/104 动态 ELF，`not found` **0** | ✅ |
| 6 | GUI 启动冒烟（offscreen） | exit 124（持续进事件循环），无 `symbol lookup` / `undefined symbol` / `cannot open shared` / 崩溃 | ✅ |
| 7 | 单帧截图（包内 ffmpeg 3.4.2） | 生成 320×240 RGB PNG 有效 | ✅ |
| 8 | 批量抽帧（包内 ffmpeg 3.4.2） | 2 秒 @ 2fps → 4 张 PNG | ✅ |
| 9 | LRC 解析单元验证 | 多时间标签拆 4 行、offset +0.5s 生效、`indexAt` 二分命中正确 | ✅ |
| 10 | 媒体类型识别 | mp3/FLAC→音频，mkv→视频，txt→非媒体 | ✅ |
| 11 | desktop MimeType | 含 video/* + audio/mpeg、audio/flac、audio/x-wav 等音频类型 | ✅ |

---

## 3. 已知边界 / 非阻断观察项

- **O-1**：bionic 工具链沿用 Qt 5.9.5 / libmpv 0.27.2 / FFmpeg 3.4.2，AV1 无解码器（PRD 定为 P2 不承诺），与 0.2.4 一致。
- **O-2**：宿主基础库（libX11 / libasound / libsmbclient 等）仍由目标系统提供，`Depends` 仅声明 `libc6, libstdc++6`；V10 SP1 真机双击播放未实测。
- **O-3**：歌词高亮窗口固定显示最近 5 行；超长歌词依赖控件换行，极端密集时间戳场景未实测。
- **O-4**：批量抽帧对超大视频（时长数小时）的耗时/磁盘占用未做硬性上限之外的实测，已用“最多导出帧数”参数兜底。
- **O-5**：`_compat` 归档成员：0.2.0～0.2.3 包曾带该麒麟安装器附加标记，0.2.4 起不再包含；标准 `dpkg -i` 不依赖该成员。此前 V11 安装失败问题用户已标记“不用了”，本次未改动该行为。

---

## 4. 判定

**功能与兼容性验证通过。** 0.3.0 包在保持 V10 SP1 glibc 2.27 兼容性与核心 257 断言全绿的前提下，完成音乐播放、本地歌词、默认音乐软件关联与抽帧四项功能。可交付安装测试。

真机（V11 / V10 SP1）双击播放、歌词同步观感、抽帧输出路径权限需在用户侧实测确认。
