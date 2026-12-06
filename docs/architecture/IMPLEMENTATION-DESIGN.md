# 信创平台本地视频播放器（xinchuang-local-player）实现设计

> 文档语言：简体中文
> 上游依据：`PRD-MVP.md`、`ADR-001`、`ADR-002`、`ADR-003`、`ADR-004`、`格式覆盖矩阵`
> 设计范围：严格限定 R-P0-01 ~ R-P0-08 八项；P1/P2 仅预留接口位置，不展开实现
> 本文是工程师批量编码的唯一实现依据，接口签名与文件树均为强约定

---

## 0. 范围与设计基线

### 0.1 本轮交付映射

| 需求 | 承载模块 | 本轮交付形态 |
|---|---|---|
| R-P0-01 本地文件打开与播放列表 | `ui/PlaylistWidget` + `app/PlaybackController` | 完整实现 |
| R-P0-02 libmpv 基础播放控制 | `player/IMpvPlayer` / `player/MpvPlayer` | 接口完整 + 实现骨架（目标环境链接 libmpv） |
| R-P0-03 轻量探测与播放画像 | `probe/IFfprobeRunner` + `core/MediaProfile` | 接口完整 + 子进程实现骨架 + 画像结构完整 |
| R-P0-04 参数预设表 | `core/ProfileRules` + `src/core/ProfileRuleTable.hpp` | 纯逻辑完整，数据表可独立替换 |
| R-P0-05 全自动后台修复与代理切换 | `core/RepairPolicy` + `core/ProgressMapper` + `app/PlaybackController` | 决策纯逻辑完整，编排层完整，子进程调用走接口 |
| R-P0-06 缓存治理 | `core/LruProxyCache` + `core/FileFingerprint` | 纯逻辑完整（2 GB 硬配额、并发上限 1） |
| R-P0-07 基础 Qt Widgets 界面 | `ui/*` | 完整实现（无 QML/Qt6、无模态交互） |
| R-P0-08 x86_64 构建骨架 | `CMakeLists.txt`、`cmake/*` | 构建骨架 + 版本清单模板（授权核对为打包阻断项） |

### 0.2 P1/P2 预留位置（本轮不实现）

- `core/Container`、`core/VideoCodec`、`core/AudioCodec` 枚举末尾预留 P1/P2 值，但不填规则表。
- `LruProxyCache::setQuota()` 预留（对应 R-P1-03 设置界面），本轮固定 2 GB，不提供 UI。
- `cmake/Toolchain-arm64.cmake`、`cmake/Toolchain-loongarch.cmake` 仅建立空占位文件，不含配置内容。
- `MpvPlayer` 的硬解/软解降级策略留 `PlayOptions::hwdecPolicy` 字段，本轮固定 `auto-safe`，不实现 R-P1-02 的自定义降级逻辑。

### 0.3 主理人已定假设（直接生效，不再回问）

1. 产品标识与安装路径：`xinchuang-local-player`，安装到 `/opt/xinchuang-local-player/`，自带库在 `/opt/xinchuang-local-player/lib/`，RUNPATH 固定 `$ORIGIN/../lib`。
2. 缓存默认配额：2 GB 硬上限，不做"可用空间 10%"动态计算；配额设置界面属 P1，本轮不做。
3. 代理切换回退容忍：≤ 3 秒；超出即判切换失败，放弃切换并保留原文件播放。
4. ffmpeg/ffprobe 以随包附带的可执行文件调用，路径通过 `AppConfig` 注入，本机测试可替换为桩实现。
5. 授权边界是打包前的阻断项；设计不得默认启用 GPL-only 组件，本轮源码不处理授权文本。
6. 开发机仅有 g++/clang++，无 Qt/CMake/FFmpeg/libmpv。所有纯逻辑模块零外部依赖、C++17、可被 g++ 直接编译；外部依赖只允许出现在 `src/probe`、`src/repair`、`src/player`、`src/ui` 四个边界模块中。

---

## 1. 实现方案与框架选型

### 1.1 核心技术难点

| 难点 | 成因 | 设计对策 |
|---|---|---|
| 零点击兼容与普通文件首帧不退化同时成立 | 重封装耗时，不能挡在首帧前 | 三级处置 + "先播后修"：需重封装者立即用尽力参数播原文件，后台低优先级生成代理后自动切换 |
| 畸形文件适配不能改内核 | 改 libmpv 会失去上游升级能力（ADR-001） | 画像驱动的**参数预设数据表**，全部适配通过 mpv 启动参数注入 |
| 探测崩溃不能影响主进程 | FFmpeg ABI 与畸形文件解析风险（ADR-002） | ffprobe 子进程 + 超时 + 失败按扩展名降级 |
| 切换点位置偏差 | 重封装重排时间戳，无法精确映射 | 相对进度 + 最近关键帧近似，≤3 s 容忍判定，超限放弃切换 |
| 磁盘静默吃满 | 代理落盘是系统行为（ADR-002） | 指纹复用 + 2 GB LRU 硬配额 + 并发上限 1 + 磁盘不足降级 |
| 本机无外部依赖却要可验证 | 环境约束（PRD 4.3） | 纯逻辑与边界**物理隔离**；依赖倒置；桩实现；header-only 自研断言，g++ 直编 |
| 三架构行为一致 | 发行版库差异（ADR-003） | 自带依赖 + 固定 RUNPATH + 版本清单；本轮先出 x86_64 骨架 |

### 1.2 框架与库选型

| 选型 | 理由 | 约束 |
|---|---|---|
| **C++17 标准库** | 纯逻辑模块只需 `std::string/vector/optional/chrono`，无第三方依赖，可被 g++ 直编 | 禁用 C++20 特性；禁用 Qt/FFmpeg/mpv 头文件进入 `include/xinchuang/core/` |
| **Qt 5.12~5.15 Widgets** | 成熟、信创发行版可得、嵌入式视频窗口成熟（`QWidget::winId()`） | 不引入 QML、Qt6；只出现在 `src/ui/` |
| **libmpv（库形式嵌入）** | ADR-001 决策；上游零修改；参数注入适配 | 只出现在 `src/player/MpvPlayer.cpp`，接口 `IMpvPlayer` 不含任何 mpv 类型 |
| **ffprobe / ffmpeg 可执行文件** | ADR-002 决策；崩溃隔离在子进程；路径配置注入 | 只出现在 `src/probe/`、`src/repair/`；本机用 `tests/stubs/` 替换 |
| **CMake ≥ 3.16** | PRD 指定；patchelf 设 RUNPATH | 构建期工具，不入运行时 |
| **自研 header-only 断言** | 本机无 GoogleTest/Catch2 | `tests/mini_test.hpp`，零依赖，单测可执行文件由 `tools/run_core_tests.sh` 逐个 g++ 编译 |
| **轻量 JSON 解析** | 只需读取 ffprobe 的 format/streams 字段 | 在 `src/probe/FfprobeJsonParser.hpp` 内自研，不引入第三方 JSON 库 |

### 1.3 架构模式

采用**分层 + 端口适配器（依赖倒置）**：

```
┌─────────────────────────────────────────────────────────┐
│  src/ui/        Qt Widgets 适配器（唯一 Qt 入口）        │
├─────────────────────────────────────────────────────────┤
│  src/app/       PlaybackController 应用编排（无 Qt 类型） │
├─────────────────────────────────────────────────────────┤
│  include/xinchuang/{probe,repair,player}/  纯虚接口       │
│  src/{probe,repair,player}/  外部依赖适配器（边界）       │
├─────────────────────────────────────────────────────────┤
│  include/xinchuang/core/ + src/core/   纯逻辑领域层       │
│  （零 Qt / 零 FFmpeg / 零 libmpv 符号，g++ 可直编）       │
└─────────────────────────────────────────────────────────┘
```

**依赖方向铁律**：`core` 不 include 任何 `probe/repair/player/ui` 头；`app` 只依赖接口与 `core`；`ui` 通过 `std::function` 回调与 `app` 通信，不直接调用边界实现。这样 `core` 六个模块可脱离全部外部依赖独立编译与单测。

---

## 2. 完整文件列表（相对路径，根目录 `/Users/h/WorkBuddy/2026-12-05-20-32-11`）

### 2.1 构建与工程骨架

| 路径 | 用途 |
|---|---|
| `CMakeLists.txt` | 顶层构建；按 `CORE / PROBE / REPAIR / PLAYER / UI / APP` 分组编译；设置 C++17、RUNPATH |
| `cmake/Dependencies.cmake` | 查找 Qt5 Widgets、libmpv；固定版本校验；统一 RUNPATH `$ORIGIN/../lib` |
| `cmake/VersionManifest.cmake.in` | 版本清单模板（Qt/libmpv/FFmpeg/编译选项/提交号） |
| `cmake/Packaging.cmake` | .deb 打包骨架（本轮仅 x86_64 目标，完整打包随 P1） |
| `cmake/Toolchain-x86_64.cmake` | x86_64 工具链配置 |
| `cmake/Toolchain-arm64.cmake` | ARM64 占位（P1/P2，本轮空文件） |
| `cmake/Toolchain-loongarch.cmake` | LoongArch 占位（P2，本轮空文件） |
| `.gitignore` | 忽略 build/、代理缓存、临时产物 |

### 2.2 公共约定头（纯逻辑，零依赖）

| 路径 | 用途 |
|---|---|
| `include/xinchuang/core/Types.hpp` | `ResultCode`、`Result<T>`、`Bytes`、`Tick` 等公共类型 |
| `include/xinchuang/core/Disposition.hpp` | 处置级别枚举 `Disposition` |

### 2.3 核心纯逻辑模块（零外部依赖，可单机单测）

| 路径 | 用途 |
|---|---|
| `include/xinchuang/core/MediaProfile.hpp` | 模块 1：播放画像数据结构及配套枚举 |
| `include/xinchuang/core/ProfileRules.hpp` | 模块 2：画像 → 处置级别 + mpv 参数预设查表接口 |
| `include/xinchuang/core/FileFingerprint.hpp` | 模块 3：size + mtime + inode + 画像摘要 的指纹计算 |
| `include/xinchuang/core/LruProxyCache.hpp` | 模块 4：代理索引、命中判定、2 GB LRU 淘汰、并发槽位状态 |
| `include/xinchuang/core/ProgressMapper.hpp` | 模块 5：相对进度 → 代理位置换算，≤3 s 回退容忍判定 |
| `include/xinchuang/core/RepairPolicy.hpp` | 模块 6：是否触发重封装 + 磁盘不足降级路径 |
| `src/core/MediaProfile.cpp` | 画像辅助方法（摘要序列化、扩展名降级猜测纯函数） |
| `src/core/ProfileRules.cpp` | 规则匹配与查表实现 |
| `src/core/ProfileRuleTable.hpp` | **数据表**：画像规则（非业务代码，可独立替换） |
| `src/core/MpvPresetTable.hpp` | **数据表**：mpv 参数预设（非业务代码，可独立替换） |
| `src/core/FileFingerprint.cpp` | FNV-1a 64 位确定性指纹实现 |
| `src/core/LruProxyCache.cpp` | LRU 索引与淘汰计划实现（不执行物理删文件） |
| `src/core/ProgressMapper.cpp` | 比例换算 + 最近关键帧 + 容忍判定 |
| `src/core/RepairPolicy.cpp` | 处置决策实现 |

### 2.4 外部边界接口（头文件，零实现依赖）

| 路径 | 用途 |
|---|---|
| `include/xinchuang/probe/FfprobeRunner.hpp` | `IFfprobeRunner` + `ProbeRequest`；子进程探测接口 |
| `include/xinchuang/repair/FfmpegRepairer.hpp` | `IFfmpegRepairer` + `RepairRequest/RepairResult`；重封装接口 |
| `include/xinchuang/player/MpvPlayer.hpp` | `IMpvPlayer` + `PlayOptions`；播放内核接口（无任何 mpv 类型） |
| `include/xinchuang/app/AppConfig.hpp` | 配置注入（ffprobe/ffmpeg 路径、缓存目录、配额、超时） |
| `include/xinchuang/app/PlaybackController.hpp` | 应用编排接口 + 回调契约 |

### 2.5 外部边界实现（允许外部依赖）

| 路径 | 用途 |
|---|---|
| `src/probe/FfprobeRunner.cpp` | 子进程调用 ffprobe（超时 + JSON 输出 + 失败降级） |
| `src/probe/FfprobeJsonParser.hpp` | 轻量 JSON 解析（边界模块内部） |
| `src/repair/FfmpegRepairer.cpp` | 子进程调用 ffmpeg `-c copy -movflags +faststart`，低优先级 + 限线程 |
| `src/player/MpvPlayer.cpp` | libmpv API 封装（唯一 include mpv 头文件的实现文件） |
| `src/app/AppConfig.cpp` | 配置默认值与校验 |
| `src/app/PlaybackController.cpp` | 探测→处置→播放→修复→切换→缓存的完整编排（用 std::function 通知 UI） |

### 2.6 Qt Widgets UI（唯一 Qt 依赖区）

| 路径 | 用途 |
|---|---|
| `include/xinchuang/ui/MainWindow.hpp` | 主窗口：组合渲染区、控制条、播放列表、状态栏 |
| `include/xinchuang/ui/PlaylistWidget.hpp` | 播放列表：单/多文件、拖拽入列、上一个/下一个、增删 |
| `include/xinchuang/ui/PlayerControlBar.hpp` | 控制条：播放/暂停/停止/seek/音量 |
| `include/xinchuang/ui/StatusBar.hpp` | 状态栏：非阻塞状态提示（无模态框、无进度对话框） |
| `include/xinchuang/ui/VideoSurface.hpp` | 视频渲染嵌入 QWidget，透出 winId 给 MpvPlayer |
| `src/ui/MainWindow.cpp` | 主窗口装配 + 回调连接 |
| `src/ui/PlaylistWidget.cpp` | 列表交互实现 |
| `src/ui/PlayerControlBar.cpp` | 控制条交互实现 |
| `src/ui/StatusBar.cpp` | 状态提示实现 |
| `src/ui/VideoSurface.cpp` | 渲染窗口实现 |
| `src/app/main.cpp` | 应用入口：QApplication + MainWindow（唯一 Qt 入口） |

### 2.7 测试与工具

| 路径 | 用途 |
|---|---|
| `tests/CMakeLists.txt` | 目标环境测试构建（依赖 CMake，仅目标环境执行） |
| `tests/mini_test.hpp` | header-only 断言与用例统计宏，零依赖 |
| `tests/test_media_profile.cpp` | 画像摘要/扩展名降级单测 |
| `tests/test_profile_rules.cpp` | 三级处置判定与预设查表单测 |
| `tests/test_file_fingerprint.cpp` | 指纹确定性与匹配单测 |
| `tests/test_lru_proxy_cache.cpp` | 命中/LRU 淘汰/配额/并发槽位单测 |
| `tests/test_progress_mapper.cpp` | 位置换算 + ≤3 s 容忍判定单测 |
| `tests/test_repair_policy.cpp` | 触发判定 + 磁盘不足降级单测 |
| `tests/stubs/FakeFfprobeRunner.hpp` | 探测桩（本机可注入固定画像） |
| `tests/stubs/FakeFfmpegRepairer.hpp` | 重封装桩（本机可模拟成功/失败/延迟） |
| `tests/stubs/FakeMpvPlayer.hpp` | 播放器桩（本机可记录调用序列） |
| `tools/run_core_tests.sh` | g++ 直编并运行全部纯逻辑单测（本机主验证入口） |
| `tools/run_all_tests.sh` | 目标环境完整测试脚本（占位，含真实样本回归入口） |

---

## 3. 关键数据结构与接口签名

> 以下签名为强约定。`core` 命名空间：`xc::core`；边界命名空间：`xc::probe` / `xc::repair` / `xc::player` / `xc::app`。
> 全部使用 `std::` 类型；不使用 Qt 类型；不使用异常作为业务控制流，统一返回 `Result<T>`。

### 3.1 公共类型

```cpp
// include/xinchuang/core/Types.hpp
namespace xc::core {

enum class ResultCode {
    Ok, InvalidArgument, NotFound, Timeout,
    ParseError, IoError, Unsupported,
    QuotaExceeded, ConcurrencyLimit, Failed
};

template <typename T>
struct Result {
    ResultCode code{ResultCode::Failed};
    T value{};
    std::string message;
    static Result ok(T v);
    static Result fail(ResultCode c, std::string msg);
    bool isOk() const noexcept;
    explicit operator bool() const noexcept;   // 等价 isOk()
};

// void 特化
template <> struct Result<void> {
    ResultCode code{ResultCode::Failed};
    std::string message;
    static Result<void> ok();
    static Result<void> fail(ResultCode c, std::string msg);
    bool isOk() const noexcept;
};

using Bytes = std::uint64_t;
using Tick  = std::uint64_t;   // 逻辑时钟，由 app 层单调递增注入

} // namespace xc::core
```

```cpp
// include/xinchuang/core/Disposition.hpp
namespace xc::core {
enum class Disposition {
    DirectPlay,    // 正常文件：默认参数直接播放
    ParamRemedy,   // 参数可补救：套用预设
    NeedRemux      // 需重封装：先播后修 + 自动切换
};
}
```

### 3.2 模块 1 — MediaProfile

```cpp
// include/xinchuang/core/MediaProfile.hpp
namespace xc::core {

enum class Container {
    Mp4, Mov, Mkv, Avi, Ts, M2ts,
    EsH264, EsH265,         // 裸 ES 流
    Unknown,
    // P1/P2 预留：MpegPs, Flv, WebM, Rm, Rmvb
};

enum class VideoCodec { H264, H2658Bit, None, Unknown /* P1/P2 预留 */ };
enum class AudioCodec { Aac, Mp3, G711, Pcm, None, Unknown /* P1/P2 预留 */ };

struct TimestampHealth {
    bool monotonic{true};
    bool negativeStart{false};
    bool hasJumps{false};
    bool authoritative{true};   // false 表示探测不可信，需走降级
};

struct MediaProfile {
    Container  container{Container::Unknown};
    VideoCodec videoCodec{VideoCodec::Unknown};
    AudioCodec audioCodec{AudioCodec::Unknown};
    int    width{0};
    int    height{0};
    double frameRate{0.0};        // 0 表示未知
    bool   hasFrameRateMeta{false};
    bool   hasIndex{false};
    bool   seekable{false};
    TimestampHealth timestamp;
    bool   durationKnown{false};
    double durationSec{0.0};
    bool   hasAudio{false};
    bool   truncated{false};
    Bytes  fileSizeBytes{0};      // 超大文件阈值判定
    std::string extension;        // 降级猜测用（含点，如 ".h264"）
    bool   probeSucceeded{true};  // false = 已按扩展名降级猜测

    // 辅助方法（纯函数，src/core/MediaProfile.cpp）
    std::string toDigestString() const;             // 稳定序列化，用于指纹摘要
    static MediaProfile guessByExtension(const std::string& ext, Bytes size);
    static bool isRawEs(Container c) noexcept;
};
}
```

### 3.3 模块 2 — ProfileRules

```cpp
// include/xinchuang/core/ProfileRules.hpp
namespace xc::core {

struct MpvPreset {
    std::string demuxer;                     // 如 "lavf" / "rawvid"，空=不注入
    std::string format;                      // 如 "h264" / "hevc"，空=不注入
    int    framerate{0};                     // 0=不注入，裸流注入 framerate=N
    std::string fflags;                      // 如 "+genpts+igndts"
    std::string masterClock{"audio"};        // "audio" / "no-audio"
    std::string syncMode{"audio"};           // 无音轨时切宽松策略
    std::string hwdecPolicy{"auto-safe"};    // P1 降级策略预留位
    std::vector<std::pair<std::string, std::string>> extraOptions;
};

struct RuleEntry {
    std::string id;                          // 稳定标识，便于回归定位
    int    priority{0};                      // 命中多条时取最高优先级
    // 匹配条件：均为可选，未设置表示该维度不参与匹配
    std::optional<Container> container;
    bool   requireRawEs{false};
    bool   requireNoFrameRateMeta{false};
    bool   requireBadTimestamp{false};
    bool   requireNoIndex{false};
    bool   requireNoAudio{false};
    bool   requireLargeFile{false};          // fileSizeBytes > 阈值
    Disposition disposition{Disposition::DirectPlay};
    MpvPreset preset;
};

class ProfileRules {
public:
    ProfileRules();                                      // 载入默认数据表
    explicit ProfileRules(std::vector<RuleEntry> table); // 注入自定义表（测试/P1 替换）
    Disposition evaluate(const MediaProfile& profile) const;
    Result<MpvPreset> lookupPreset(const MediaProfile& profile,
                                   Disposition d) const;
    const std::vector<RuleEntry>& table() const noexcept;
private:
    std::vector<RuleEntry> table_;
};

} // namespace xc::core
```

**数据表约定**（`src/core/ProfileRuleTable.hpp`，`static const std::vector<RuleEntry> kDefaultRules`）：

| 规则 id | 条件 | disposition | 预设要点 |
|---|---|---|---|
| `normal` | 兜底（优先级 0） | DirectPlay | 空预设 |
| `raw-es-h264` | `requireRawEs` + 容器 EsH264 | ParamRemedy | `demuxer=lavf`, `format=h264`, `framerate=N`（N 取画像 frameRate，未知时按配置默认 25） |
| `raw-es-h265` | `requireRawEs` + 容器 EsH265 | ParamRemedy | `format=hevc`, `framerate=N` |
| `bad-timestamp` | `requireBadTimestamp` | ParamRemedy | `fflags=+genpts+igndts`, `masterClock=audio` |
| `no-audio` | `requireNoAudio` | ParamRemedy | `masterClock=no-audio`, `syncMode=lenient` |
| `broken-index` | `requireNoIndex` | NeedRemux | 尽力预设（供"先播"阶段） |

> 顺序叠加规则：`evaluate` 取所有命中项中 `priority` 最高者；`lookupPreset` 按优先级从低到高合并预设字段（高优先级覆盖），使"裸流 + 时间戳异常 + 无音轨"可叠加。这不是 P1 功能，是 P0 必需的稳健性。

### 3.4 模块 3 — FileFingerprint

```cpp
// include/xinchuang/core/FileFingerprint.hpp
namespace xc::core {

struct FileMeta {                 // 由调用方通过 stat 填充，本模块不做 I/O
    Bytes  size{0};
    std::uint64_t mtimeNs{0};
    std::uint64_t inode{0};
    std::string path;
};

struct ProfileDigest { std::string value; };  // 画像摘要（16 位十六进制）
struct Fingerprint  { std::string value; };   // 完整指纹（32 位十六进制）

class FileFingerprint {
public:
    static ProfileDigest digest(const MediaProfile& profile);           // 基于 toDigestString()
    static Fingerprint  compute(const FileMeta& meta,
                                const ProfileDigest& digest);          // FNV-1a 64 位组合
    static bool matches(const Fingerprint& a, const Fingerprint& b) noexcept;
    static bool metaMatches(const FileMeta& cached, const FileMeta& now) noexcept;
                                   // size + mtime + inode 三项相等，用于缓存快速命中
};
}
```

> **确定性要求**：使用内联 FNV-1a 64 位，不用 `std::hash`（实现相关），保证 x86_64/ARM64/LoongArch 与本机测试得到同一指纹。

### 3.5 模块 4 — LruProxyCache

```cpp
// include/xinchuang/core/LruProxyCache.hpp
namespace xc::core {

constexpr Bytes kDefaultQuotaBytes = 2ULL * 1024ULL * 1024ULL * 1024ULL; // 2 GB 硬上限
constexpr int  kMaxConcurrentRepairs = 1;

struct ProxyEntry {
    Fingerprint fingerprint;
    FileMeta    sourceMeta;                 // 用于 findByMeta 快速命中
    ProfileDigest digest;                   // 画像摘要快照
    std::string proxyPath;
    Bytes  fileSizeBytes{0};                // 代理占用磁盘大小
    Tick   lastAccessTick{0};
    bool   ready{false};                    // 代理已生成完毕
    bool   generating{false};               // 正在生成中
};

struct EvictionPlan {
    std::vector<std::string> pathsToRemove; // 供调用方执行物理删除
    Bytes bytesFreed{0};
};

class LruProxyCache {
public:
    explicit LruProxyCache(Bytes quotaBytes = kDefaultQuotaBytes);
    Result<std::string> findByMeta(const FileMeta& meta, Tick now);  // 命中：更新 LRU 并返回代理路径
    Result<std::string> find(const Fingerprint& fp, Tick now);
    void    upsert(const ProxyEntry& entry, Tick now);
    bool    tryAcquireSlot() noexcept;      // 并发上限 1
    void    releaseSlot() noexcept;
    bool    isSlotBusy() const noexcept;
    EvictionPlan planEviction(Bytes requiredBytes) const;  // 按 lastAccessTick 升序淘汰
    void    applyEviction(const EvictionPlan& plan);        // 仅更新内存索引，不删物理文件
    Bytes   usedBytes() const noexcept;
    void    setQuota(Bytes quota) noexcept;  // P1 预留，本轮 UI 不暴露
    std::size_t size() const noexcept;
};
}
```

> 纯逻辑边界：本类**不调用文件系统删除**。`applyEviction` 只从索引移除条目并返回待删路径，物理删除由 `app` 层执行，便于单测断言淘汰计划。

### 3.6 模块 5 — ProgressMapper

```cpp
// include/xinchuang/core/ProgressMapper.hpp
namespace xc::core {

constexpr double kDefaultRollbackToleranceSec = 3.0;

struct ProgressMapping {
    double proxyPositionSec{0.0};   // 目标 seek 位置（最近关键帧）
    double rollbackSec{0.0};        // 相对映射位置的回退量
    bool   acceptable{false};       // rollbackSec <= 容忍阈值
};

class ProgressMapper {
public:
    explicit ProgressMapper(double toleranceSec = kDefaultRollbackToleranceSec);
    ProgressMapping map(double originalPosSec,
                        double originalDurationSec,
                        double proxyDurationSec,
                        const std::vector<double>& keyframePositionsSec) const;
    bool withinTolerance(double rollbackSec) const noexcept;
    double toleranceSec() const noexcept;
private:
    double toleranceSec_;
};
}
```

> 算法约定：`ratio = originalPos / originalDuration`（时长未知或为 0 时按 `proxyDuration == originalPos` 退化处理）；`target = ratio * proxyDuration`；在关键帧集合中取 `<= target` 的最大值作为 `proxyPositionSec`；`rollbackSec = target - proxyPositionSec`。无关键帧数据时 `proxyPositionSec = target`、`rollbackSec = 0`。`acceptable` 由阈值判定，`false` 时上层放弃切换。

### 3.7 模块 6 — RepairPolicy

```cpp
// include/xinchuang/core/RepairPolicy.hpp
namespace xc::core {

enum class RepairDecision {
    Skip,               // 无需修复（直接播 / 参数可补救 / 已缓存）
    RemuxNeeded,        // 触发后台重封装
    DegradeNoSpace,     // 磁盘不足，放弃修复，保留原文件
    DegradeBusy         // 并发槽位占满，本轮放弃（不排队，避免堆积）
};

struct RepairContext {
    Disposition disposition{Disposition::DirectPlay};
    bool   fingerprintCached{false};
    bool   slotAvailable{false};
    Bytes  availableDiskBytes{0};
    Bytes  cacheUsedBytes{0};
    Bytes  quotaBytes{kDefaultQuotaBytes};
};

struct RepairVerdict {
    RepairDecision decision{RepairDecision::Skip};
    std::string reason;
};

class RepairPolicy {
public:
    RepairVerdict decide(const RepairContext& ctx) const;
};
}
```

> 判定顺序（短路）：`disposition != NeedRemux → Skip` → `fingerprintCached → Skip` → `!slotAvailable → DegradeBusy` → `availableDiskBytes < requiredEstimate → DegradeNoSpace` → `cacheUsedBytes >= quotaBytes → planEviction 由上层执行后再判` → `RemuxNeeded`。`requiredEstimate` 采用保守值 `min(原文件大小, max(代理预估, 256 MB))` 的简化式，具体系数写在实现常量中并加注释。

### 3.8 边界接口

```cpp
// include/xinchuang/probe/FfprobeRunner.hpp
namespace xc::probe {
struct ProbeRequest {
    std::string filePath;
    std::string ffprobePath;   // 配置注入，本机可指向桩
    int timeoutMs{2000};
};
class IFfprobeRunner {
public:
    virtual ~IFfprobeRunner() = default;
    virtual xc::core::Result<xc::core::MediaProfile> probe(const ProbeRequest& req) = 0;
};
}
```

```cpp
// include/xinchuang/repair/FfmpegRepairer.hpp
namespace xc::repair {
struct RepairRequest {
    std::string sourcePath;
    std::string proxyPath;
    std::string ffmpegPath;    // 配置注入，本机可指向桩
    int niceLevel{10};         // 低优先级
    int maxThreads{2};         // 限线程
};
struct RepairResult { bool success{false}; std::string message; };
class IFfmpegRepairer {
public:
    virtual ~IFfmpegRepairer() = default;
    virtual RepairResult repair(const RepairRequest& req) = 0;  // 由 app 放在后台线程调用
};
}
```

```cpp
// include/xinchuang/player/MpvPlayer.hpp
namespace xc::player {
struct PlayOptions {
    std::string path;
    xc::core::MpvPreset preset;
    std::string hwdecPolicy{"auto-safe"};
};
class IMpvPlayer {
public:
    virtual ~IMpvPlayer() = default;
    virtual xc::core::Result<void> initialize(void* embedWindowId) = 0;
    virtual xc::core::Result<void> play(const PlayOptions& opts) = 0;
    virtual void pause() = 0;
    virtual void resume() = 0;
    virtual void stop() = 0;
    virtual xc::core::Result<void> seek(double sec, bool absolute) = 0;
    virtual void setVolume(int vol) = 0;               // 0..100
    virtual double positionSec() const = 0;
    virtual double durationSec() const = 0;
    virtual void setEndCallback(std::function<void()> cb) = 0;
    virtual void setErrorCallback(std::function<void(std::string)> cb) = 0;
};
}
```

```cpp
// include/xinchuang/app/AppConfig.hpp
namespace xc::app {
struct AppConfig {
    std::string ffprobePath{"/opt/xinchuang-local-player/bin/ffprobe"};
    std::string ffmpegPath{"/opt/xinchuang-local-player/bin/ffmpeg"};
    std::string cacheDir;                 // 默认 QStandardPaths 等价位置，由 app 注入绝对路径
    xc::core::Bytes cacheQuota{xc::core::kDefaultQuotaBytes};
    int probeTimeoutMs{2000};
    double defaultFrameRate{25.0};        // 裸流无帧率元数据时的兜底
    double rollbackToleranceSec{3.0};
};
}
```

```cpp
// include/xinchuang/app/PlaybackController.hpp
namespace xc::app {
struct PlaybackCallbacks {
    std::function<void(const std::string&)> onStatus;    // 非阻塞状态栏文本
    std::function<void(double)> onPosition;              // 进度回读
    std::function<void(double)> onDuration;              // 时长回读
    std::function<void()>      onPlaybackEnded;
};

class PlaybackController {
public:
    PlaybackController(const AppConfig& cfg,
                       std::unique_ptr<xc::probe::IFfprobeRunner> probe,
                       std::unique_ptr<xc::repair::IFfmpegRepairer> repairer,
                       std::unique_ptr<xc::player::IMpvPlayer> player);
    ~PlaybackController();
    void setCallbacks(PlaybackCallbacks cb);
    xc::core::Result<void> openFile(const std::string& path);   // 单文件
    void setPlaylist(const std::vector<std::string>& paths);    // R-P0-01 列表
    void next(); void prev();                                    // R-P0-01
    void play(); void pause(); void stop();                      // R-P0-02
    void seek(double sec);                                       // R-P0-02
    void setVolume(int vol);                                     // R-P0-02
private:
    struct Impl; std::unique_ptr<Impl> impl_;                     // Pimpl，隔离边界类型
};
}
```

> `PlaybackController` 使用 Pimpl，头文件只 include `<memory>/<functional>/<string>`，不泄漏 Qt/FFmpeg/mpv 类型；`ui` 只与此头交互。

### 3.9 类关系图

```mermaid
classDiagram
    class ResultCode {
        <<enumeration>>
        Ok
        InvalidArgument
        NotFound
        Timeout
        ParseError
        IoError
        Unsupported
        QuotaExceeded
        ConcurrencyLimit
        Failed
    }
    class Disposition {
        <<enumeration>>
        DirectPlay
        ParamRemedy
        NeedRemux
    }
    class MediaProfile {
        +Container container
        +VideoCodec videoCodec
        +AudioCodec audioCodec
        +int width
        +int height
        +double frameRate
        +bool hasFrameRateMeta
        +bool hasIndex
        +bool seekable
        +TimestampHealth timestamp
        +bool durationKnown
        +double durationSec
        +bool hasAudio
        +bool truncated
        +Bytes fileSizeBytes
        +string extension
        +bool probeSucceeded
        +toDigestString() string
        +guessByExtension(ext, size) MediaProfile
        +isRawEs(c) bool
    }
    class ProfileRules {
        -vector~RuleEntry~ table_
        +ProfileRules()
        +ProfileRules(table)
        +evaluate(profile) Disposition
        +lookupPreset(profile, d) Result~MpvPreset~
        +table() vector~RuleEntry~
    }
    class RuleEntry {
        +string id
        +int priority
        +optional~Container~ container
        +bool requireRawEs
        +bool requireBadTimestamp
        +bool requireNoIndex
        +bool requireNoAudio
        +Disposition disposition
        +MpvPreset preset
    }
    class MpvPreset {
        +string demuxer
        +string format
        +int framerate
        +string fflags
        +string masterClock
        +string syncMode
        +string hwdecPolicy
    }
    class FileFingerprint {
        +digest(profile) ProfileDigest
        +compute(meta, digest) Fingerprint
        +matches(a, b) bool
        +metaMatches(cached, now) bool
    }
    class FileMeta {
        +Bytes size
        +uint64 mtimeNs
        +uint64 inode
        +string path
    }
    class LruProxyCache {
        -Bytes quotaBytes
        -vector~ProxyEntry~ entries
        -bool slotBusy
        +findByMeta(meta, now) Result~string~
        +find(fp, now) Result~string~
        +upsert(entry, now)
        +tryAcquireSlot() bool
        +releaseSlot()
        +planEviction(required) EvictionPlan
        +applyEviction(plan)
        +usedBytes() Bytes
        +setQuota(quota)
    }
    class ProxyEntry {
        +Fingerprint fingerprint
        +FileMeta sourceMeta
        +string proxyPath
        +Bytes fileSizeBytes
        +Tick lastAccessTick
        +bool ready
        +bool generating
    }
    class ProgressMapper {
        -double toleranceSec_
        +map(origPos, origDur, proxyDur, keyframes) ProgressMapping
        +withinTolerance(rollback) bool
    }
    class RepairPolicy {
        +decide(ctx) RepairVerdict
    }
    class IFfprobeRunner {
        <<interface>>
        +probe(req) Result~MediaProfile~
    }
    class FfprobeRunner {
        +probe(req) Result~MediaProfile~
    }
    class IFfmpegRepairer {
        <<interface>>
        +repair(req) RepairResult
    }
    class FfmpegRepairer {
        +repair(req) RepairResult
    }
    class IMpvPlayer {
        <<interface>>
        +initialize(winId) Result~void~
        +play(opts) Result~void~
        +pause()
        +resume()
        +stop()
        +seek(sec, abs) Result~void~
        +setVolume(vol)
        +positionSec() double
        +durationSec() double
    }
    class MpvPlayer {
        +initialize(winId) Result~void~
        +play(opts) Result~void~
        +seek(sec, abs) Result~void~
    }
    class PlaybackController {
        -Impl impl_
        +openFile(path) Result~void~
        +setPlaylist(paths)
        +next()
        +prev()
        +play()
        +pause()
        +stop()
        +seek(sec)
        +setVolume(vol)
    }
    class MainWindow {
        +openFile(path)
        +onStatus(text)
        +onPosition(pos)
    }

    RuleEntry "1..*" -- ProfileRules : 数据表
    ProfileRules ..> MpvPreset : 查表产出
    MediaProfile <.. ProfileRules : evaluate 输入
    MediaProfile <.. FileFingerprint : digest 输入
    FileMeta <.. FileFingerprint : compute 输入
    ProxyEntry "1" *-- FileMeta
    ProxyEntry "1..*" -- LruProxyCache : 索引条目
    FileFingerprint <.. LruProxyCache : Fingerprint 键
    MediaProfile <.. RepairPolicy : decide 输入
    LruProxyCache <.. PlaybackController
    ProgressMapper <.. PlaybackController
    RepairPolicy <.. PlaybackController
    ProfileRules <.. PlaybackController
    IFfprobeRunner <|.. FfprobeRunner
    IFfmpegRepairer <|.. FfmpegRepairer
    IMpvPlayer <|.. MpvPlayer
    PlaybackController --> IFfprobeRunner : 探测
    PlaybackController --> IFfmpegRepairer : 后台修复
    PlaybackController --> IMpvPlayer : 播放控制
    MainWindow --> PlaybackController : 回调解耦
```

---

## 4. 程序调用时序图

### 4.1 场景 A：首次打开需重封装文件（先播后修 + 自动切换）

```mermaid
sequenceDiagram
    autonumber
    actor U as 用户
    participant W as MainWindow
    participant C as PlaybackController
    participant FG as FileFingerprint
    participant L as LruProxyCache
    participant FP as IFfprobeRunner
    participant R as ProfileRules
    participant RP as RepairPolicy
    participant M as IMpvPlayer
    participant FR as IFfmpegRepairer
    participant PM as ProgressMapper

    U->>W: 打开/拖入录像文件
    W->>C: openFile(path)
    C->>C: stat(path) 得到 FileMeta
    C->>L: findByMeta(meta, now)
    L-->>C: NotFound（首次打开）
    C->>FP: probe(ffprobePath, path, timeoutMs)
    FP-->>C: Result~MediaProfile~（子进程 JSON，失败则扩展名降级）
    C->>FG: digest(profile) + compute(meta, digest)
    FG-->>C: Fingerprint
    C->>R: evaluate(profile)
    R-->>C: NeedRemux
    C->>M: play(原文件, 尽力预设) 注：立即出首帧
    M-->>W: onStatus("播放中")
    C->>RP: decide({NeedRemux, slotAvailable, disk, quota})
    RP-->>C: RemuxNeeded
    C->>L: tryAcquireSlot() / planEviction(required)
    L-->>C: slot=true, evictionPlan
    C->>C: 按 plan 物理删除旧代理 + applyEviction
    C->>L: upsert({fingerprint, generating=true})
    C->>FR: repair(后台线程, nice=10, threads=2)
    FR-->>C: RepairResult(success, proxyPath)
    C->>L: upsert({ready=true, fileSizeBytes})
    C->>M: positionSec() / durationSec()
    M-->>C: 原文件当前位置与时长
    C->>PM: map(pos, origDur, proxyDur, keyframes)
    PM-->>C: ProgressMapping(proxyPos, rollback, acceptable)
    alt acceptable == true（回退 <= 3s）
        C->>M: play(代理, 预设)
        C->>M: seek(proxyPos, absolute)
        M-->>W: onStatus("已切换到优化代理")
    else acceptable == false（回退 > 3s）
        C->>M: 保持原文件播放（不切换）
        M-->>W: onStatus("位置偏差过大，保留原文件播放")
    end
    C->>L: releaseSlot()
```

### 4.2 场景 B：再次打开同一文件（指纹命中，不重复生成代理）

```mermaid
sequenceDiagram
    autonumber
    actor U as 用户
    participant W as MainWindow
    participant C as PlaybackController
    participant L as LruProxyCache
    participant FG as FileFingerprint
    participant M as IMpvPlayer

    U->>W: 再次打开同一文件
    W->>C: openFile(path)
    C->>C: stat(path) 得到 FileMeta
    C->>L: findByMeta(meta, now)
    L->>L: metaMatches(size, mtime, inode) + ready
    L-->>C: Ok(proxyPath)，并更新 lastAccessTick
    C->>FG: digest(缓存画像摘要) 校验一致性
    FG-->>C: matches == true
    C->>M: play(proxyPath)
    M-->>W: onStatus("命中缓存代理，直接播放")
    Note over C,FP: 本场景不调用 IFfprobeRunner、不调用 IFfmpegRepairer
```

### 4.3 场景 C：磁盘不足降级（不影响播放）

```mermaid
sequenceDiagram
    autonumber
    actor U as 用户
    participant W as MainWindow
    participant C as PlaybackController
    participant R as ProfileRules
    participant RP as RepairPolicy
    participant L as LruProxyCache
    participant M as IMpvPlayer

    U->>W: 打开需重封装文件
    C->>R: evaluate(profile)
    R-->>C: NeedRemux
    C->>M: play(原文件, 尽力预设)
    C->>RP: decide({NeedRemux, availableDiskBytes 小})
    RP-->>C: DegradeNoSpace
    C->>L: planEviction(required) 尝试清理旧代理
    L-->>C: evictionPlan（清理后仍不足）
    C->>M: 保持原文件播放
    M-->>W: onStatus("磁盘空间不足，已按原文件播放")
    Note over C: 记日志，不弹窗、不阻塞、不重试
```

---

## 5. 依赖包清单

```text
【构建期（目标环境）】
- CMake >= 3.16                       : 顶层构建与按架构打包
- g++ >= 8 或 clang++ >= 10           : C++17 编译器
- patchelf                            : 写 RUNPATH = $ORIGIN/../lib

【运行时自带（随包附带，不读系统库）】
- Qt 5.12 ~ 5.15 Widgets             : Core / Gui / Widgets，仅 src/ui 与 main.cpp
- libmpv（锁定版本，LGPL 兼容编译）   : 仅 src/player/MpvPlayer.cpp 链接
- ffmpeg / ffprobe 可执行文件（同版本）: 子进程探测与 -c copy 重封装，路径配置注入

【测试期】
- 无第三方测试框架                   : tests/mini_test.hpp 自研 header-only 断言
- g++ / clang++                      : 直接编译 tests/test_*.cpp + src/core/*.cpp

【明确不引入】
- QML / Qt6、GoogleTest / Catch2、第三方 JSON 库、任何 GPL-only 编译开关

【授权边界（打包前阻断，本轮源码不处理文本）】
- FFmpeg / libmpv 编译选项须保持 LGPL 兼容；不得默认启用 --enable-gpl / --enable-nonfree
- 版本清单记录实际编译选项与提交号，供打包前核对
```

---

## 6. 有序任务列表（不超过 5 项，按可一次性交付的模块分组）

### T01 — 项目基础设施与构建骨架

- **优先级**：P0（阻断项，必须先完成）
- **前置依赖**：无
- **产出文件**：`CMakeLists.txt`、`cmake/Dependencies.cmake`、`cmake/VersionManifest.cmake.in`、`cmake/Packaging.cmake`、`cmake/Toolchain-x86_64.cmake`、`cmake/Toolchain-arm64.cmake`（空占位）、`cmake/Toolchain-loongarch.cmake`（空占位）、`include/xinchuang/core/Types.hpp`、`include/xinchuang/core/Disposition.hpp`、`.gitignore`、`tools/run_core_tests.sh`
- **实现要点**：
  - CMake 强制 `CMAKE_CXX_STANDARD 17`；按 `CORE/PROBE/REPAIR/PLAYER/UI/APP` 分组；`BUILD_RPATH`/`INSTALL_RPATH` 设为 `$ORIGIN/../lib`
  - `Result<T>` 与 `Result<void>` 实现完整（含 `isOk()`、`operator bool`）
  - `run_core_tests.sh` 逐个 g++ 编译 `tests/test_*.cpp` 并运行，失败即退出
- **验收**：`g++ -std=c++17 -Iinclude -fsyntax-only` 可编译两个公共头；脚本框架可执行（此时无测试文件，跳过）

### T02 — 核心数据层纯逻辑模块（模块 1/2/3）

- **优先级**：P0
- **前置依赖**：T01
- **产出文件**：`include/xinchuang/core/MediaProfile.hpp`、`include/xinchuang/core/ProfileRules.hpp`、`include/xinchuang/core/FileFingerprint.hpp`、`src/core/MediaProfile.cpp`、`src/core/ProfileRules.cpp`、`src/core/ProfileRuleTable.hpp`、`src/core/MpvPresetTable.hpp`、`src/core/FileFingerprint.cpp`、`tests/test_media_profile.cpp`、`tests/test_profile_rules.cpp`、`tests/test_file_fingerprint.cpp`
- **实现要点**：规则表与预设表以 `static const` 数据形式维护，业务代码只做匹配与合并；指纹用内联 FNV-1a；画像摘要序列化字段顺序固定
- **验收**：三个测试文件 g++ 直编全绿；覆盖"裸流+时间戳异常+无音轨"叠加预设、扩展名降级、指纹确定性

### T03 — 核心调度层纯逻辑模块（模块 4/5/6）

- **优先级**：P0
- **前置依赖**：T01、T02（RepairPolicy 与 LruProxyCache 依赖 MediaProfile / Disposition / Fingerprint / FileMeta）
- **产出文件**：`include/xinchuang/core/LruProxyCache.hpp`、`include/xinchuang/core/ProgressMapper.hpp`、`include/xinchuang/core/RepairPolicy.hpp`、`src/core/LruProxyCache.cpp`、`src/core/ProgressMapper.cpp`、`src/core/RepairPolicy.cpp`、`tests/test_lru_proxy_cache.cpp`、`tests/test_progress_mapper.cpp`、`tests/test_repair_policy.cpp`
- **实现要点**：LRU 淘汰只产出计划不删文件；槽位布尔状态严格并发上限 1；回退容忍默认 3.0 s，边界值 `==3.0` 判可接受
- **验收**：三个测试文件 g++ 直编全绿；覆盖 2 GB 配额淘汰顺序、命中更新时间、>3 s 判失败、磁盘不足降级

### T04 — 外部边界接口实现与应用编排

- **优先级**：P0
- **前置依赖**：T01、T02（FfprobeRunner 输出画像；编排使用 ProfileRules / FileFingerprint）
- **产出文件**：`include/xinchuang/probe/FfprobeRunner.hpp`、`include/xinchuang/repair/FfmpegRepairer.hpp`、`include/xinchuang/player/MpvPlayer.hpp`、`include/xinchuang/app/AppConfig.hpp`、`include/xinchuang/app/PlaybackController.hpp`、`src/probe/FfprobeRunner.cpp`、`src/probe/FfprobeJsonParser.hpp`、`src/repair/FfmpegRepairer.cpp`、`src/player/MpvPlayer.cpp`、`src/app/AppConfig.cpp`、`src/app/PlaybackController.cpp`、`tests/stubs/FakeFfprobeRunner.hpp`、`tests/stubs/FakeFfmpegRepairer.hpp`、`tests/stubs/FakeMpvPlayer.hpp`
- **实现要点**：三个边界实现只 include 各自接口与必要外部 SDK；`PlaybackController` 用 Pimpl；所有外部进程路径来自 `AppConfig`；修复在 `std::thread` 中执行并通过回调回到 UI 线程（UI 线程亲和性由 T05 保证）
- **验收**：在没有 Qt/FFmpeg/libmpv 的本机，仅用三个 Fake 桩 + T02/T03 纯逻辑即可编译并跑通 `openFile` 的三级处置分支

### T05 — Qt Widgets 界面与集成

- **优先级**：P0
- **前置依赖**：T02、T03、T04
- **产出文件**：`include/xinchuang/ui/MainWindow.hpp`、`include/xinchuang/ui/PlaylistWidget.hpp`、`include/xinchuang/ui/PlayerControlBar.hpp`、`include/xinchuang/ui/StatusBar.hpp`、`include/xinchuang/ui/VideoSurface.hpp`、`src/ui/MainWindow.cpp`、`src/ui/PlaylistWidget.cpp`、`src/ui/PlayerControlBar.cpp`、`src/ui/StatusBar.cpp`、`src/ui/VideoSurface.cpp`、`src/app/main.cpp`、`tests/CMakeLists.txt`、`tools/run_all_tests.sh`
- **实现要点**：唯一 Qt 依赖区；`main.cpp` 是唯一 QApplication 入口；UI 通过 `PlaybackCallbacks` 接收状态，全部 `Qt::QueuedConnection` 跨线程投掷；全程无 `QMessageBox`/模态进度对话框；播放列表支持拖拽入列与上一个/下一个
- **验收**：目标环境构建通过；状态栏能显示"播放中/已切换代理/磁盘不足"三类非阻塞提示；UI 操作不阻塞播放线程

> 说明：T01~T05 全部为 MVP 阻断项，故优先级统一 P0；任务按"基础设施 → 数据层 → 调度层 → 边界与编排 → UI 集成"顺序交付，T02/T03/T04 之间除 T02→T03、T02→T04 外无多余线性依赖。

### 任务依赖图

```mermaid
graph LR
    T01[T01 项目基础设施与构建骨架] --> T02[T02 数据层纯逻辑 模块1-3]
    T01 --> T04[T04 边界接口与编排]
    T02 --> T03[T03 调度层纯逻辑 模块4-6]
    T02 --> T04
    T03 --> T05[T05 Qt UI 与集成]
    T04 --> T05
```

---

## 7. 跨文件共享约定

1. **命名空间**：`xc::core`（纯逻辑）、`xc::probe` / `xc::repair` / `xc::player`（边界接口与实现）、`xc::app`（配置与编排）、`xc::ui`（仅 UI）。禁止跨层反向 include。
2. **返回值**：所有可能失败的操作返回 `xc::core::Result<T>`；禁止用异常承载业务失败；边界实现内部异常须在边界内捕获并转为 `Result`。
3. **错误处理**：`ResultCode` 语义固定；`message` 为中文可读文本，仅用于状态栏/日志，不用于控制流。
4. **时间单位**：内部进度、时长、超时统一用 `double` 秒；文件 mtime 用 `uint64_t` 纳秒；LRU 用单调递增 `Tick`（由 app 层注入，不读系统时钟，保证单测可复现）。
5. **指纹确定性**：跨架构统一用内联 FNV-1a 64 位；画像摘要字段顺序固定（见 `MediaProfile::toDigestString()`）；禁止使用 `std::hash`。
6. **缓存约定**：配额固定 2 GB（`kDefaultQuotaBytes`）；并发上限 1（`kMaxConcurrentRepairs`）；`LruProxyCache` 不执行物理删除，只返回 `EvictionPlan`，物理删除由 `PlaybackController` 执行并记日志。
7. **切换约定**：回退容忍 3.0 s（`kDefaultRollbackToleranceSec`），`rollbackSec <= 3.0` 判可接受；`> 3.0` 放弃切换、保留原文件，并在状态栏给出非阻塞提示。
8. **外部工具路径**：一律从 `AppConfig::ffprobePath/ffmpegPath` 注入；硬编码路径只允许出现在 `AppConfig` 默认值中，便于本机测试替换为桩。
9. **授权**：FFmpeg/libmpv 编译选项保持 LGPL 兼容，默认不启用 GPL-only 组件；本轮源码不处理授权文本，打包前核对由交付流程负责。
10. **UI 线程约定**：`PlaybackController` 的所有回调经 `Qt::QueuedConnection` 投掷到 UI 线程；UI 不直接调用边界实现；任何修复/探测失败都不得产生模态交互。
11. **编码与语言**：源码 UTF-8；注释与用户可见文本为简体中文；日志文本包含模块名前缀（如 `[probe]`、`[repair]`）。
12. **P1/P2 隔离**：预留枚举值与字段不得在本轮填充规则；`cmake/Toolchain-arm64.cmake` 等占位文件本轮为空，不得写入未经验证的配置。

---

## 8. 待明确事项

> 以下为主理人已定假设之外、仍需在项目推进中由主理人/目标环境确认的事项；本设计已给出保守默认，不阻塞编码。

1. **ffprobe 采样参数**：`-probesize` / `-analyzeduration` / `-read_intervals` 的具体取值需按真实 NVR 样本调校；本设计默认 `timeoutMs=2000`、只读头部，不扫全文件。
2. **裸流默认帧率**：无帧率元数据时 `AppConfig::defaultFrameRate` 取 25；若现场以 50 fps 为主需调此值（属配置，不改代码结构）。
3. **代理预估大小系数**：`RepairPolicy` 中 `requiredEstimate` 的保守系数需用 20 个坏样本实测校准；当前实现取保守上界并在代码注释标明。
4. **关键帧来源**：`ProgressMapper` 的关键帧位置列表由谁产出（ffprobe 采样 vs ffmpeg 输出 vs mpv 内置）尚需定；本设计假定由 `PlaybackController` 在切换前从探测结果或代理探测中获取，缺省为空时退化为直接比例映射。
5. **缓存目录位置**：信创环境下遵循 XDG 缓存目录的等价实现，路径由 `app` 注入；具体目录名（如 `~/.cache/xinchuang-local-player/proxy`）需在打包前确认。
6. **音画偏差测量口径**：PRD 待确认问题 5；本设计不在代码层假定容差，只保证"以音频时钟为主 / 无音轨切宽松同步"的策略注入。
7. **样本授权与保管**：PRD 待确认问题 6；真实样本回归在目标环境执行，本轮不提供样本。
8. **高 DPI 与主题**：PRD 待确认问题 8；本轮 UI 只做基础布局，不做高 DPI/主题适配。
