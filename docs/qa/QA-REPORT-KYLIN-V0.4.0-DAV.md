# QA 报告 — HQvPlayer v0.4.0（大华专有 DAV 原生支持）

- 版本：`0.4.0`（0.3.2 → 0.4.0，新功能，minor +1）
- 日期：2026-12-09
- 交付物：`build/package/hqvplayer_0.4.0_amd64.deb`
  - 大小：44,988,028 字节
  - SHA256：`726b0c249d203c7608cb905ad1a4d6062bb551e3521cc7b388679f4642c86ed6`

---

## 1. 问题与根因

用户提供真实样本 `NVR_ch1_main_20261209000000_20261209000059.dav`（17,080,442 字节），反馈"不识别，打不开"。

**取证结论**：该文件是大华 NVR 专有封装，不是 MPEG-TS/PS，也不是裸流。

```
offset 0x000 : 44 41 48 55 41 22 00 00 00 00 12 6b 3b 00 12 6b   "DAHUA" + 0x400 字节文件头
offset 0x400 : 44 48 41 56 fd 00 00 00 ...                       "DHAV" 块头，type=0xFD
offset 0x428 : 00 00 00 01 09 10 00 00 00 01 67 4d 00 20 ...     H.264 AUD + SPS
```

**为什么 0.3.2 打不开**：随包 FFmpeg 3.4.2 没有 `dhav` 解封装器（`ffmpeg -h demuxer=dhav` → `Unknown format 'dhav'`）。0.3.2 的兜底是"依次强制 mpegts/mpeg/h264/hevc"，对该样本只走到 `h264` 裸流兜底：能猜出 1280×960@25fps，但**无时长、无音频、无索引、NAL 里混入块头垃圾**，实际不可用。

## 2. 修复方案

新增独立模块 `xc::dav::DavRemuxer`（`src/dav/DavRemuxer.cpp`，纯 POSIX，不触碰 `src/core|probe|repair|player` 黑名单），按 FFmpeg 官方 `libavformat/dhav.c` 的块格式实现解封装：

- 块头 24 字节：`"DHAV"` + type(1) + subtype(1) + channel(1) + subnumber(1) + frame_number(4) + **frame_length(4)** + date(4) + timestamp(2) + ext_length(1) + checksum(1)
- 块长度自洽（`frame_length` 含块尾 8 字节 `"dhav"` + 回退偏移），已用全文件 3,987 块验证：解析终点点位与文件长度完全一致，尾部剩余 0 字节
- 扩展区按官方 `parse_ext()` 解析：`0x80`(宽高) / `0x81`(视频编码+帧率) / `0x83`(音频声道+编码+采样率索引) 等
- 类型分流：`0xFD` 关键帧、`0xFC` 非关键帧 → 视频裸流；`0xF0` 音频 → 音频裸流；`0xF1` JSON 元数据跳过
- 编码映射与官方一致：视频 `0x2/0x4/0x8→h264`、`0xC→hevc`、`0x1→m4v`、`0x3→mjpeg`；音频 `0x0E→alaw`、`0x0A/0x16→mulaw`、`0x0C/0x10→s16le`、`0x1A→aac` 等
- 重封装：调用随包 ffmpeg，`-c copy` 转 Matroska（**音视频零重编码**）；音频封装失败自动退化为纯视频
- 编排层（`PlaybackController`）：`isDahuaDav()` 命中后走专用入口，绕开 ffprobe/后台修复链路；转换在后台线程执行，完成即开播；结果按「路径+大小+mtime」FNV-1a 指纹缓存到 `~/.cache/hqvplayer/dav/*.mkv`

## 3. 样本实测结果

样本参数：**H.264 Main 1280×960 @25fps + G.711 A-law 16kHz 单声道，62.0 秒**

| 项 | 结果 |
|---|---|
| 块解析 | 3,987 块（32 关键帧 / 1,518 非关键帧 / 1,550 音频 / 887 元数据），长度链自洽，尾部 0 字节残留 |
| 解封装 | 视频 1,550 帧 / 15,863,040 字节；音频 1,550 块 / 992,000 字节（640 B/块 × 40 ms） |
| 重封装产物 | 16,874,907 字节 Matroska，`Duration 00:01:02.00, start 0.000000` |
| 流信息 | `Video: h264 (Main) yuvj420p 1280x960 25fps` + `Audio: pcm_alaw 16000 Hz mono` |
| 全片解码 | `ffmpeg -v error -i out.mkv -f null -` → **零错误输出**，退出码 0 |
| 画面抽检 | 1s / 20s / 45s 抽帧均为正常监控画面（2F 电梯厅，叠加时间戳 `2026-12-09 00:00:18`），无花屏、无灰块 |
| GUI 端到端 | `hqvplayer <样本.dav>` 启动后自动转换并写入缓存 `22b2733875400f84.mkv`（16,874,907 字节），进程正常驻留 |
| 二次打开 | 缓存文件 mtime/大小未变 → 命中缓存路径，不再重复转换 |

## 4. 回归与兼容性

| 项 | 结果 |
|---|---|
| 核心回归 | **12 个测试程序 / 257 断言 / 0 失败**（权威入口 `tools/run_core_tests.sh`） |
| 黑名单 | `src/core`、`src/probe`、`src/repair`、`src/player`、`tests/**` 零改动（新增 `src/dav/DavRemuxer.cpp` 属新增目录） |
| 全包 ELF | 104 个，GLIBC 上限 **2.27**（V10 SP1 兼容性保持） |
| 依赖闭包 | 全 ELF `ldd` 缺失 **0** |
| 版本一致性 | CMake `VERSION 0.4.0` / `PKG_VERSION="0.4.0"` / control `Version: 0.4.0` / VersionManifest `0.4.0` / README / 文件名，六处一致 |
| 包元数据 | `Depends: libc6, libstdc++6`，无新增运行时依赖（解封装为内置代码，不依赖 ffmpeg 的 dhav） |

## 5. 已知限制

1. **只覆盖大华 `DAHUA`/`DHAV` 封装**。海康（`.mp4`/`.h264` 私有头）、宇视等其他厂商私有格式不在本次范围。
2. **首次打开需要转换**，耗时与文件大小近似线性（本样本 17 MB 约 0.6 秒；1 GB 量级约 30–40 秒），转换期间状态栏提示"正在解析大华 DAV 封装"。二次打开直接命中缓存。
3. **缓存占用**：转换结果约为源文件的 1.0 倍，存放在 `~/.cache/hqvplayer/dav`，源文件变动（大小/mtime）会自动重新转换，旧缓存不自动清理。
4. **ADPCM 音频（编码号 0x0D）** 无裸流解封装器，会退化为纯视频播放。
5. **本机无法目视确认视频窗口渲染**：开发机为 Wayland/XWayland 且包内 libmpv 未编入 `gpu` vo（既有问题，与本次改动无关），画面渲染需在目标机确认；解码正确性已用全片零错误 + 抽帧目视证明。
6. **真实多通道/子码流混合样本未覆盖**：本次仅有一个 `ch1_main` 主码流样本，副码流（sub stream）与带智能信息叠加的样本待补测。

## 6. 复现命令

```bash
# 解封装 + 重封装（独立验证，手工工具不参与正式构建）
g++ -std=c++17 -I include tools/manual/dav_remux_probe.cpp src/dav/DavRemuxer.cpp -o /tmp/dav_probe
LD_LIBRARY_PATH=<pkg>/opt/hqvplayer/lib \
  /tmp/dav_probe <样本.dav> <pkg>/opt/hqvplayer/bin/ffmpeg /tmp/dav_out.mkv
LD_LIBRARY_PATH=<pkg>/opt/hqvplayer/lib \
  <pkg>/opt/hqvplayer/bin/ffprobe /tmp/dav_out.mkv
```
