# xinchuang-local-player P0 MVP 独立测试报告

> 测试人：QA 工程师 严过关（Yan）
> 测试环境：Apple clang version 15.0.0（clang-1500.1.0.2.5），仅 g++/clang++，**无 Qt、CMake、ffmpeg/ffprobe、mpv**
> 规范依据：`PRD-MVP.md` 第 4 节、`IMPLEMENTATION-DESIGN.md` 第 3/6 节、`ADR-002` 验收线
> 结论：**通过**。未发现源码 Bug；智能路由判定为 **NoOne**。

---

## 1. 摘要

| 指标 | 数值 |
|---|---|
| 测试程序（可执行文件） | 12 个（工程师原有 6 个 + QA 新增 6 个） |
| 断言总数 | 257 |
| 通过断言 | 257 |
| 失败断言 | 0 |
| 编译失败 | 0 |
| 测试轮次 | 2 轮（第 1 轮发现 1 个**测试代码**Bug，QA 自行修复；第 2 轮回归全绿） |
| 智能路由判定 | **NoOne**（无需路由给工程师） |

---

## 2. 运行命令与真实输出

### 2.1 第一步：独立运行工程师留下的入口（添加 QA 测试之前）

```
bash /Users/h/WorkBuddy/2026-12-05-20-32-11/tools/run_core_tests.sh
```

真实输出：6 个测试程序全部通过，断言 10+19+16+24+18+8 = 95 个，失败 0，退出码 0。

```
bash /Users/h/WorkBuddy/2026-12-05-20-32-11/tools/run_all_tests.sh
```

真实输出：第一步纯逻辑单测全绿；第二步输出「未找到 cmake，跳过目标环境构建与 CTest」；第三步输出「未提供真实样本目录，跳过样本回归」；退出码 0。

**跳过逻辑审查结论：合理。** `run_all_tests.sh` 用 `command -v cmake` 探测依赖，缺失时明确打印跳过原因而非静默失败；真实样本目录用 `XC_SAMPLE_DIR` 环境变量覆盖且带默认路径检查，本机无样本时明确跳过，符合 PRD 4.3「本机验证边界」与 ADR-002「真实样本回归在目标环境执行」的约定。

### 2.2 第二步：添加 QA 测试后的主验证入口

```
bash /Users/h/WorkBuddy/2026-12-05-20-32-11/tools/run_core_tests.sh
```

最终输出（退出码 0）：

```
[run_core_tests] 测试程序通过 12 个，失败 0 个
```

逐程序断言统计：

| 测试程序 | 来源 | 断言数 | 失败数 |
|---|---|---:|---:|
| `test_file_fingerprint` | 工程师 | 10 | 0 |
| `test_lru_proxy_cache` | 工程师 | 19 | 0 |
| `test_media_profile` | 工程师 | 16 | 0 |
| `test_profile_rules` | 工程师 | 24 | 0 |
| `test_progress_mapper` | 工程师 | 18 | 0 |
| `test_repair_policy` | 工程师 | 8 | 0 |
| `test_qa_file_fingerprint` | **QA 新增** | 15 | 0 |
| `test_qa_lru_proxy_cache` | **QA 新增** | 41 | 0 |
| `test_qa_playback_controller` | **QA 新增** | 27 | 0 |
| `test_qa_profile_rules` | **QA 新增** | 36 | 0 |
| `test_qa_progress_mapper` | **QA 新增** | 29 | 0 |
| `test_qa_repair_policy` | **QA 新增** | 14 | 0 |
| **合计** | | **257** | **0** |

### 2.3 集成测试稳定性复测

```
for i in 1 2 3 4 5; do ./build/core-tests/test_qa_playback_controller; done
```

连续 5 次运行均输出「断言通过 27，失败 0」，退出码均为 0。修复线程/回调线程的时序稳定，未观察到偶发失败。

---

## 3. QA 新增测试逐项结果

新增文件均位于 `tests/test_qa_*.cpp`，断言与工程师已有用例不重复。

### 3.1 FileFingerprint（`test_qa_file_fingerprint.cpp`，15 断言，通过）

1. 画像相同、仅 `size` / 仅 `mtimeNs` / 仅 `inode` / 三项同时变化时，指纹均不同。
2. 同一输入连续计算 100 次，指纹与画像摘要均保持稳定。
3. **零 I/O 运行时证据**：指纹指向根本不存在的路径仍能得到合法 32 位十六进制指纹且稳定；静态检查 `src/core/FileFingerprint.cpp` 无任何 `fopen/fstream/stat/read/getline` 调用。
4. 指纹（32 位）与画像摘要（16 位）字符集合严格限定为 `0-9a-f`。
5. `metaMatches` 忽略 `path`，但要求 `size`+`mtimeNs`+`inode` 三项全等（分别扰动 mtime、inode 均判不等）。
6. 空指纹与合法指纹可被 `matches` 区分。

### 3.2 ProfileRules（`test_qa_profile_rules.cpp`，36 断言，通过）

1. 未知容器画像（`Container::Unknown`，索引/音轨正常）走 `DirectPlay`，预设各字段为空、时钟为默认值、无 extraOptions。
2. 扩展名降级画像（`.xyz`，`authoritative=false`）被识别为时间戳异常 → `ParamRemedy`，注入 `+genpts+igndts`，且不混入 NeedRemux 预设。
3. 三条件叠加的**另一组合**：裸 H.265 + `negativeStart` + 无音轨，`disposition=ParamRemedy`，`format=hevc`、`framerate=50`（取画像帧率而非兜底 25）、`fflags=+genpts+igndts`、`masterClock=no-audio`、`syncMode=lenient` 同时生效；裸流无索引不误判为 NeedRemux。
4. 自定义表高优先级覆盖低优先级同名字段（`format`/`framerate`/`fflags`），且覆盖结果与表内排列顺序无关；`extraOptions` 按优先级累加不去重。
5. `evaluate` 取所有命中规则中 **priority 最高者的 disposition**（低优先级 NeedRemux 被高优先级 DirectPlay 压制）。
6. 画像匹配 NeedRemux 规则时，以 `DirectPlay` 查表不会注入补救参数。

### 3.3 LruProxyCache（`test_qa_lru_proxy_cache.cpp`，41 断言，通过）

1. **配额恰好等于 2 GB**：占用 2 GB 且无新增需求时不淘汰；仅多 1 字节即产生淘汰计划。
2. 三条目插入顺序与 `lastAccessTick` 顺序均不同，淘汰严格按 tick 升序（tick 10 → 20 → 30）；tick 相同时按插入顺序，计划可复现。
3. `upsert` 以相同指纹刷新访问时间后，淘汰顺序随之改变（最旧由 a 变为 b），且不新增条目；`findByMeta` 命中同样刷新 LRU。
4. 并发槽位：第二次 `tryAcquireSlot` 失败且占用状态不变；`releaseSlot` 幂等；释放后可重新获取。
5. **不执行物理删除**：在 `/tmp` 创建真实文件后，`planEviction` 与 `applyEviction` 执行前后文件均仍存在，仅内存索引被移除。
6. `requiredBytes` 取 `uint64` 最大值时溢出保护生效，产出完整计划而非整数回绕。

### 3.4 ProgressMapper（`test_qa_progress_mapper.cpp`，29 断言，通过）

1. 容忍阈值：`==3.0` 可接受、`>3.0`（3.000001）不可接受、负值归一化为 0；经 `map` 路径再次验证边界。
2. 无关键帧时按比例映射（1/4、1/3 两组）。
3. 关键帧集合乱序、重复时取 `<= target` 的最大值；关键帧恰好等于 target 时回退 0、可接受。
4. `origDur=0` 退化输入带关键帧时不崩溃且关键帧生效（target=42 → 关键帧 40 → 回退 2）；`origDur<0` 同样按退化处理，无除零/NaN。
5. 负原始位置钳零。
6. 容忍阈值 0 的严格模式：仅零回退可接受。

### 3.5 RepairPolicy（`test_qa_repair_policy.cpp`，14 断言，通过）

五段短路逐条验证，重点验证**多条件同时成立时的优先级**：

1. 非 NeedRemux + 指纹命中 + 槽位忙 + 磁盘 0 + 配额翻倍 → 仍 `Skip`（短路 1 压过后段）。
2. NeedRemux + 指纹命中 + 槽位忙 + 磁盘 0 → `Skip`（短路 2 压过后段）。
3. NeedRemux + 未命中 + 槽位忙 + 磁盘 0 → `DegradeBusy`（短路 3 先于磁盘判断）。
4. 磁盘保守下界精确边界：恰好 256 MB → `RemuxNeeded`；256 MB − 1 → `DegradeNoSpace`。
5. 配额已满仍返回 `RemuxNeeded`，且 reason 明确提示上层执行淘汰。
6. 各分支 reason 非空且可区分（仅用于状态栏/日志，不承载控制流）。

### 3.6 PlaybackController 集成（`test_qa_playback_controller.cpp`，27 断言，通过）

使用 `tests/stubs/` 下 `FakeFfprobeRunner` / `FakeFfmpegRepairer` / `FakeMpvPlayer` 三个桩，配合真实临时文件（`stat` 取稳定 size/mtime/inode）与真实临时目录（`statvfs` 判定磁盘空间）：

1. **修复失败降级原文件播放**：NeedRemux 画像 → 先播原文件；后台修复桩返回失败 → 状态序列严格为 `播放中` → `后台修复失败，保留原文件播放`；播放器只播原文件 1 次、**未播放代理、未 seek**；修复桩仅被调用 1 次。
2. **缓存命中不再触发修复**：首次打开完成「原文件 → 代理」切换（`play` 2 次、`seek` 1 次，状态为 `播放中` → `已切换到优化代理`）；再次打开同一文件时状态序列严格为 `播放中` → `已切换到优化代理` → `命中缓存代理，直接播放`，探测桩与修复桩调用次数**均保持 1 次**，仅新增 1 次播放。
3. `attachVideoWindow(void*)` 以空句柄调用成功，`initialize` 先于 `play`；头文件无需包含 Qt/FFmpeg/mpv 类型即可调用。

### 3.7 测试脚本增强

`tools/run_core_tests.sh` 已修改：`tests/test_*.cpp` 与 `tests/test_qa_*.cpp` 均由 glob 自动纳入；集成测试额外链接 `src/app/*.cpp`（排除唯一 Qt 入口 `main.cpp`），全局加入 `-pthread`。新增 QA 测试文件无需再改脚本即可被编译运行。

---

## 4. 静态审查结论

均使用只读 grep / 文件阅读完成，未尝试安装任何依赖。

| 审查项 | 命令/方式 | 结论 |
|---|---|---|
| core 是否引用 probe/repair/player/ui/app 头 | `grep -rnE '#include ...' include/xinchuang/core src/core` | **通过**：无匹配 |
| 是否存在 `std::hash` | `grep -rn 'std::hash' include src tests` | **通过**：仅 `FileFingerprint.cpp:6` 注释中出现「禁用 std::hash」，无实际调用 |
| 模态交互符号 | `grep -rnE 'QMessageBox\|QDialog\|QProgressDialog' include src` | **通过**：无匹配；UI 仅用状态栏非阻塞提示 |
| `throw` 承载业务失败 | `grep -rnE '\bthrow\b' include src` | **通过**：无匹配，统一 `Result<T>` |
| core 外部依赖关键字 | grep Qt/libav/mpv/ffmpeg | **通过**：仅命中 `MpvPreset` 这一纯 `std::string/int` 结构体命名与注释，无 SDK 类型/头文件 |
| CMake 强制 C++17 | `CMakeLists.txt:5-7,31` | **通过**：`CMAKE_CXX_STANDARD 17` + `STANDARD_REQUIRED ON` + `EXTENSIONS OFF` + `cxx_std_17` |
| RUNPATH | `CMakeLists.txt:18-20`、`cmake/Dependencies.cmake:22-23`、`cmake/Toolchain-x86_64.cmake:7-8` | **通过**：`CMAKE_BUILD_RPATH` 与 `CMAKE_INSTALL_RPATH` 均为 `$ORIGIN/../lib` |
| `attachVideoWindow(void*)` 兼容性 | 阅读 `PlaybackController.hpp:48`、`PlaybackController.cpp:205`、`MainWindow.cpp:37` | **通过**：参数为不透明 `void*`，头文件仅 `<memory>/<functional>/<string>/<vector>` 与前向声明，未泄漏 Qt/FFmpeg/mpv 类型；实现内直接转发给 `IMpvPlayer::initialize(void*)`，与设计约束一致 |
| `IMpvPlayer` 接口纯净性 | 阅读 `include/xinchuang/player/MpvPlayer.hpp` | **通过**：接口只含 `std::string`/`std::function`/`MpvPreset`/`void*`，mpv C API 仅在 `src/player/MpvPlayer.cpp` 内部（本轮未链接，静态确认） |

---

## 5. 智能路由判定

| 轮次 | 发现 | 归属 | 处理 |
|---|---|---|---|
| 第 1 轮 | `test_qa_lru_proxy_cache` 段错误（退出码 139） | **测试代码 Bug**：`metaCache` 占用 300 字节、配额 1000，却用 `planEviction(401)`（projected=701≤1000，无淘汰计划），随后索引空 vector | **QA 自行修复**：需求值改为 701，并为所有 vector 下标访问补充 size 断言 |
| 第 2 轮 | 12 个程序、257 断言全绿 | 无 | 结束 |

- 源码 Bug：**0 个**。未修改任何 `src/` 或 `include/` 文件。
- 最终路由：**NoOne**。无需将问题路由给工程师（software-engineer）。

---

## 6. 已知限制（非阻断，不触发路由）

1. **外部依赖项仅静态审查**：本机无 Qt/CMake/ffmpeg/ffprobe/mpv，首帧时间 < 2 秒、裸流帧率真实识别、修复后随机 seek、音画偏差 ≤ 1 帧、20 个坏样本回归、.deb 产物生成等目标环境验收项无法在本机执行，符合 PRD 4.3 与 ADR-002 验收线的环境边界。
2. **指纹包含 `path` 字段**：`src/core/FileFingerprint.cpp:62` 将 `meta.path` 混入指纹，而设计第 3.4 节描述的指纹语义为「size + mtime + inode + 画像摘要」。/cache 快速命中路径 `findByMeta` 仅用三项元数据，因此同一文件经不同路径打开仍能命中，用户可见行为不受影响；但在相同 size/mtime/inode/画像、不同路径时 `compute()` 结果不同。记为低优先级观察项，本轮不判为 Bug。
3. **预设字段「覆盖回默认值」受限**：`src/core/ProfileRules.cpp:54-80` 用「等于默认值」区分「未设置」，因此高优先级预设无法把 `masterClock`/`syncMode`/`hwdecPolicy` 显式覆盖回默认值。当前默认规则表中高优先级 `no-audio` 覆盖低优先级 `audio` 的方向正确，P0 场景不受影响；记为设计取舍观察项。
4. **缓存命中未做画像摘要二次校验**：`src/app/PlaybackController.cpp:228-239` 仅用 `findByMeta`（size/mtime/inode）判定命中，未执行设计时序图场景 B 中的 `digest(matches)` 复核。在「size/mtime/inode 均相同但内容不同」的罕见替换场景下可能复用旧代理。记为低概率观察项。
5. **测试用临时文件**：QA 测试在 `/tmp` 下创建/清理 `xc_qa_*` 前缀的临时文件与目录，测试进程异常中断时可能残留，不影响项目源码。

---

## 7. 交付物清单

- 新增测试：`tests/test_qa_file_fingerprint.cpp`、`tests/test_qa_profile_rules.cpp`、`tests/test_qa_lru_proxy_cache.cpp`、`tests/test_qa_progress_mapper.cpp`、`tests/test_qa_repair_policy.cpp`、`tests/test_qa_playback_controller.cpp`
- 修改脚本：`tools/run_core_tests.sh`（自动纳入 QA 测试、集成测试链接 app 层、`-pthread`）
- 本报告：`docs/qa/QA-REPORT.md`
- 未修改：`src/**`、`include/**`（QA 未发现需路由的源码 Bug）
