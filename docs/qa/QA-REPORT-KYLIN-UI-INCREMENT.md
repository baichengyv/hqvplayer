# QA-REPORT-KYLIN-UI-INCREMENT

# HQvPlayer 银河麒麟 V11 六项增量功能 · QA 独立验证报告

| 项 | 内容 |
|---|---|
| 报告编号 | QA-REPORT-KYLIN-UI-INCREMENT |
| 验证人 | 严过关（Yan）· QA 工程师 |
| 验证日期 | 2026-12-07 19:20 ~ 19:42 CST |
| 被测提交 | `c93d02c feat: 灰蓝皮肤、目录浏览、全屏、快进快退与倍速、播放暂停合并` + `d8f3e71 fix: 补齐灰蓝皮肤 hover 态色值 #9dc0ec`（本地未 push；该提交原 hash 为 `719afca`，仅 amend 消息，源码 blob 未变，见 §12.1） |
| 对照基线 | `891ae57 HQvPlayer v0.1.0: 银河麒麟 V11 移植、简洁 UI 与自包含 .deb 打包` |
| 项目根目录 | `/home/pompeii/WorkBuddy/2026-12-05-21-59-50/xinchuang-local-player` |
| 测试轮次 | **第 1 轮（发现 1 项外观偏差）→ 工程师修复 → 第 2 轮定向回归（全部通过）**，2 轮硬上限内结案 |
| 智能路由判定 | **NoOne**（第 2 轮回归全绿，无残留 FAIL；详见 §12） |

---

## 1. 测试环境

| 项 | 实测值 |
|---|---|
| 系统 | 银河麒麟桌面操作系统 V11（x86_64），Wayland 会话 + `DISPLAY=:0` |
| 权限 | 用户 `pompeii`，无 sudo；全程未写系统目录 |
| 编译器 | `.local-deps/root/usr/bin/g++` 12（来自 `source tools/kylin-env.sh` 自检） |
| CMake | `.local-deps/root/usr/bin/cmake` 3.28.3 |
| Qt5 | 5.15.19（pkg-config Qt5Widgets） |
| libmpv | 1.107.0（pkg-config mpv） |
| Qt 平台 | `QT_QPA_PLATFORM=xcb` |
| git | `.local-deps/root/usr/bin/git`，需 `GIT_EXEC_PATH=.local-deps/root/usr/lib/git-core` |
| ffprobe / ffmpeg | `/usr/bin/ffprobe`、`/usr/bin/ffmpeg`（本地前缀未解包，阶段 C 未覆盖） |

环境自检真实输出（摘录）：

```text
[env] g++        -> .../xinchuang-local-player/.local-deps/root/usr/bin/g++ (12)
[env] cmake      -> .../xinchuang-local-player/.local-deps/root/usr/bin/cmake (cmake version 3.28.3)
[env] pkg-config Qt5Widgets -> 5.15.19 / mpv -> 1.107.0
[env] 运行时     -> XC_FFPROBE=/usr/bin/ffprobe XC_FFMPEG=/usr/bin/ffmpeg CACHE=/home/pompeii/.cache/hqvplayer/proxy QT_QPA_PLATFORM=xcb
```

---

## 2. 独立构建验证

### 2.1 增量构建（`build/kylin`）

命令：`source tools/kylin-env.sh && cmake --build build/kylin --parallel`

真实输出关键行：

```text
[ 35%] Built target xc_ui
[ 65%] Built target xc_player
[ 93%] Built target xc_app
[100%] Built target hqvplayer
BUILD_RC=0
```

说明：本地构建目录已是最新状态，故增量构建全部显示 `Built target`（无重编译），RC=0。**此日志本身不能证明新文件被编译**，因此追加两项独立证据。

### 2.2 新文件编译证据（对象文件 + 干净构建）

**证据 A —— 对象文件与构建规则：**

```text
=== Object file proof ===
-rw-rw-r-- 1 pompeii pompeii 129680 12月 7日 19:27 DirectoryBrowserWidget.cpp.o
-rw-rw-r-- 1 pompeii pompeii  45110 12月 7日 19:27 DirectoryBrowserWidget.cpp.o.d

=== build.make contains new file ===
92:CMakeFiles/xc_ui.dir/src/ui/DirectoryBrowserWidget.cpp.o: CMakeFiles/xc_ui.dir/flags.make
96: .../g++ $(CXX_DEFINES) $(CXX_INCLUDES) $(CXX_FLAGS) -MD -MT CMakeFiles/xc_ui.dir/src/ui/DirectoryBrowserWidget.cpp.o ... -c .../src/ui/DirectoryBrowserWidget.cpp
```

**证据 B —— 全新目录冷构建（`/tmp/qa-clean-build`，从零 configure + build）：**

命令：`cmake -S . -B /tmp/qa-clean-build -DXC_BUILD_TESTS=ON -DXC_ENABLE_GPL=OFF && cmake --build /tmp/qa-clean-build --parallel`

真实输出关键行：

```text
CONFIGURE_RC=0
CLEAN_BUILD_RC=0
11:[ 12%] Building CXX object CMakeFiles/xc_ui.dir/src/ui/DirectoryBrowserWidget.cpp.o
[ 98%] Linking CXX executable bin/hqvplayer
[100%] Built target hqvplayer
```

**判定：PASS。** 新文件确实进入编译链并可从一个空目录完整构建出 GUI 可执行文件。

`CMakeLists.txt:111-116` 同时具备 `file(GLOB ... CONFIGURE_DEPENDS)` 与显式 `list(APPEND XC_UI_SOURCES .../DirectoryBrowserWidget.cpp)` + `list(REMOVE_DUPLICATES)`，即使 CMake 缓存未重跑 configure 也不会漏编或重复编译。

---

## 3. 核心回归验证（12 / 257）

命令：`source tools/kylin-env.sh && bash tools/run_core_tests.sh`

真实输出完整摘录：

```text
[run_core_tests] 编译 test_file_fingerprint ...
[run_core_tests] 运行 test_file_fingerprint ...
[test_file_fingerprint] 断言通过 10，失败 0
[run_core_tests] 编译 test_lru_proxy_cache ...
[test_lru_proxy_cache] 断言通过 19，失败 0
[run_core_tests] 编译 test_media_profile ...
[test_media_profile] 断言通过 16，失败 0
[run_core_tests] 编译 test_profile_rules ...
[test_profile_rules] 断言通过 24，失败 0
[run_core_tests] 编译 test_progress_mapper ...
[test_progress_mapper] 断言通过 18，失败 0
[run_core_tests] 编译 test_qa_file_fingerprint ...
[test_qa_file_fingerprint] 断言通过 15，失败 0
[run_core_tests] 编译 test_qa_lru_proxy_cache ...
[test_qa_lru_proxy_cache] 断言通过 41，失败 0
[run_core_tests] test_qa_playback_controller 额外链接 src/app（排除 main.cpp）
[run_core_tests] 编译 test_qa_playback_controller ...
[run_core_tests] 运行 test_qa_playback_controller ...
[app] 后台重封装失败：模拟重封装失败
[test_qa_playback_controller] 断言通过 27，失败 0
[run_core_tests] 编译 test_qa_profile_rules ...
[test_qa_profile_rules] 断言通过 36，失败 0
[run_core_tests] 编译 test_qa_progress_mapper ...
[test_qa_progress_mapper] 断言通过 29，失败 0
[run_core_tests] 编译 test_qa_repair_policy ...
[test_qa_repair_policy] 断言通过 14，失败 0
[run_core_tests] 编译 test_repair_policy ...
[run_core_tests] 运行 test_repair_policy ...
[test_repair_policy] 断言通过 8，失败 0
[run_core_tests] 测试程序通过 12 个，失败 0 个
CORE_RC=0
```

独立复算断言数：

```text
10+19+16+24+18+15+41+27+36+29+14+8 = 257
```

**判定：PASS —— 12 个程序 / 257 条断言 / 失败 0 / 退出码 0，实测达成。** `[app] 后台重封装失败：模拟重封装失败` 属于 `test_qa_playback_controller` 刻意模拟的失败分支日志，非测试失败。

---

## 4. 边界核对（core / probe / repair / tests 零改动）

### 4.1 git 路径级核对

命令：`GIT_EXEC_PATH=.local-deps/root/usr/lib/git-core .local-deps/root/usr/bin/git diff --name-only 891ae57..HEAD -- src/core src/probe src/repair tests`

输出：**空**（无任何路径）。

`git diff 891ae57..HEAD -- tests/stubs/FakeMpvPlayer.hpp` 输出：**空**。

`git status --short` 输出：**空**（工作树干净，无未提交改动）。

### 4.2 基线校核（两份 62 行基线）

- `.local-deps/baseline.sha256` 与 `build/kylin/baseline.sha256` 均 62 行，`diff` 结果为空（两份完全一致）。
- 两份基线均未被 git 跟踪（`git ls-files | grep baseline` 为空），属于就地刷新的工作副本文件。
- `sha256sum -c build/kylin/baseline.sha256` 从仓库根执行：**62 条全部"成功"，RC=0**。注意：这说明基线已被刷新到当前状态，**不能单独用来证明源码未改**，必须与 git 历史比对。
- 将 62 条基线逐条与 `git show 891ae57:<path> | sha256sum` 比对，结果为**恰好 10 条变更**，全部落在 UI / player 条目：

```text
CHANGED: include/xinchuang/app/PlaybackController.hpp
CHANGED: include/xinchuang/player/MpvPlayer.hpp
CHANGED: include/xinchuang/ui/MainWindow.hpp
CHANGED: include/xinchuang/ui/PlayerControlBar.hpp
CHANGED: src/app/PlaybackController.cpp
CHANGED: src/player/MpvPlayer.cpp
CHANGED: src/ui/MainWindow.cpp
CHANGED: src/ui/PlayerControlBar.cpp
CHANGED: src/ui/PlaylistWidget.cpp
CHANGED: src/ui/StatusBar.cpp
TOTAL_CHANGED=10
```

该 10 条与 `git diff --name-only 891ae57..HEAD` 在基线覆盖路径下的结果**完全一致**，均为本轮六项功能有意修改的范围。其余 52 条（含全部 `src/core/**`、`src/probe/**`、`src/repair/**`、`tests/**`）与基线提交逐字节一致。

**判定：PASS。** core / probe / repair / tests 零改动；基线 10 条变更全部为有意修改；`tests/stubs/FakeMpvPlayer.hpp` 确认未改。

---

## 5. 六项功能逐条判定

| # | 功能 | 判定 | 核心证据 |
|---|---|---|---|
| 1 | 灰蓝皮肤 | **PASS（第 2 轮）** | 第 1 轮发现 hover 色 `#9dc0ec` 缺失（记为部分满足）；工程师在 `d8f3e71` 补齐 4 处 hover 规则后，第 2 轮实测 4 处命中、旧色值仍零残留、圆角 12px 到位，转 PASS（详见 §5.1 与 §12） |
| 2 | 右侧目录浏览 | **PASS** | `MainWindow.cpp:71-75` QTabWidget 双页；`DirectoryBrowserWidget.cpp:58-78` 过滤代理；`:142-144` 隐藏 1~3 列；`:148-153` 三个信号槽；CMake 已编入新文件 |
| 3 | 全屏按钮 | **PASS** | `PlayerControlBar.cpp:80` 按钮；`:134-136` 回调；`MainWindow.cpp:175-183` showFullScreen/showNormal + 文字同步；`PlayerControlBar.cpp:201-205` 文字切换 |
| 4 | 快进快退 + 倍速 | **PASS** | `PlayerControlBar.cpp:78-79,128-133` ±10s；`:88-95,137-143` 7 档倍速；`MainWindow.cpp:162-173` 钳制；`:184-186` → `PlaybackController.cpp:421-423` → `MpvPlayer.cpp:192-199` |
| 5 | 标题 | **PASS** | `MainWindow.cpp:93` `setWindowTitle(QString::fromUtf8("HQvPlayer"))`；源码中无标题后缀"· 本地视频"（仅残留于打开文件对话框标题与 tooltip，属不同文案） |
| 6 | 圆角 + 播放暂停合并 | **PASS** | `PlayerControlBar.hpp:48` 仅 `playPauseButton_`；`PlayerControlBar.cpp:75,194-199` 文字切换；12px 圆角多处；状态同步覆盖全部入口（详见 §5.2） |

### 5.1 功能 1 灰蓝皮肤 —— 部分满足（1 项外观偏差）

**已核实做到：**

- 5 个配色落点全部覆盖：`MainWindow.cpp:27-43`（`kAppStyle`）、`PlayerControlBar.cpp:36-64`（`kControlStyle`）、`PlaylistWidget.cpp:20-25`、`StatusBar.cpp:9-13`、`DirectoryBrowserWidget.cpp:24-43`（`kBrowserStyle`）。
- 旧色值零残留命令输出：

```text
=== old colors residual (src/include) ===
NONE
```

- 色值出现次数统计（src/ui + include/xinchuang/ui）：

```text
#232a36    6     #2b3444   10     #3c4a5e   14
#9fb0c6    6     #e2e9f2    8     #7aa5d8    7
#9dc0ec    0  <-- 规格要求的 hover 色，全仓缺失
#3d5f8a    7     #dce6f2    1
```

- 圆角：QPushButton / QComboBox / QTabWidget pane / QTabBar tab / QTreeView / QListWidget 均为 `border-radius: 12px`。

**偏差：**

- 规格色板明确列出 `hover #9dc0ec`，但 `#9dc0ec` 在 `src/`、`include/`、`docs/`、全仓（排除构建/依赖目录）均为 **0 次出现**。
- 实际 hover 实现为：`PlayerControlBar.cpp:42` `QPushButton:hover { background: #3d5f8a; border-color: #7aa5d8; }`（选中色+强调色）、`MainWindow.cpp:42` `QTabBar::tab:hover:!selected { background: #334d70; }`、pressed 态同样使用 `#334d70`。hover 反馈本身存在且使用色板内颜色，但**未按规格使用指定 hover 色**。
- 定性：外观/规格一致性问题，不影响功能可用性；按逐条判定表记为"部分满足"，归属 Engineer（详见 §8 问题 1）。

### 5.2 功能 6 状态同步覆盖审查（重点易错点）

`setPlayingState` 所有入口均经 `MainWindow::setPlaying()`（`MainWindow.cpp:99-102`）统一翻转，逐个入口核实：

| 入口 | 代码位置 | 是否同步 |
|---|---|---|
| `MainWindow::openFile`（外部入口） | `MainWindow.cpp:218-226` | `setPlaying(true)` ✓ |
| 列表双击 / 拖放 / 目录双击 → `activateFile` | `MainWindow.cpp:104-111` | `setPlaying(true)` ✓ |
| 文件对话框 `openFilesDialog` | `MainWindow.cpp:203-216` | `setPlaying(true)` ✓ |
| 停止按钮 | `MainWindow.cpp:149-155` | `setPlaying(false)` ✓ |
| 播放结束回调 | `MainWindow.cpp:122-131` | `setPlaying(false)` ✓ |
| 播放/暂停 toggle | `MainWindow.cpp:137-148` | `setPlaying(false/true)` ✓ |

**toggle 顺序重点核实结论：正确。** `MainWindow.cpp:141-147` 先按当前 `playing_` 决定调用 `controller_->pause()` / `controller_->play()`，**之后**才调用 `setPlaying(...)` 翻转状态并显示文字；不会因先翻转状态而导致"按钮显示与实际播放状态相反"。

`playPauseButton_->setCheckable(true)`（`PlayerControlBar.cpp:76`）与 `setPlayingState` 内的 `setChecked(playing)`（`:196`）配合：Qt 点击时先切换 checked 再发 `clicked`，回调随后按 `playing_` 重新 `setChecked` 到正确值，两者一致，无竞争。

### 5.3 功能 2 目录浏览代码质量抽查

- **生命周期**：`model_`、`proxy_`、`tree_`、两个按钮均以 `this` 为父对象；`buttonLayout` 经 `rootLayout->addLayout()` 由 Qt 接管；无裸 `new` 未托管对象，无重复 delete。
- **QString 路径编码**：`DirectoryBrowserWidget.cpp:175` 使用 `model_->filePath(sourceIndex)`（QString）、`:188` `info.absoluteFilePath()`；`MainWindow.cpp:109` `path.toStdString()`（Qt5 为 UTF-8），中文/空格路径安全。
- **过滤代理**：`DirectoryBrowserWidget.cpp:64-77` `filterAcceptsRow` 返回 `info.isDir() || isVideoFile(info)`，目录始终放行，视频按 11 种后缀白名单（`:49-53`）小写匹配放行；隐藏 1~3 列（`:142-144`）。
- **信号槽**：双击 → `onTreeDoubleClicked`（`:148-149`）、上级目录 → `cdUp`（`:150-151`）、加入列表 → `addSelectedToPlaylist`（`:152-153`），三个入口均已连接；MainWindow 侧 `setFileActivatedCallback` / `setFilesAddedCallback` 也已接（`MainWindow.cpp:196-200`）。
- **小观察（非缺陷）**：`cdUp()` 在选中项为普通文件时，`QDir(file).cdUp()` 会跳到文件所在目录，行为合理；`collectVideos` 对目录递归收集并按大小写不敏感排序，符合"加入列表"语义。

### 5.4 功能 4 倍速链路与 mpv 参数类型（重点核实）

- 全链路逐层确认：`PlayerControlBar.cpp:88-95` 7 档选项（1.0X / 1.25X / 1.5X / 2X / 4X / 8X / 16X）→ `:137-143` `itemData(index).toDouble()` → `MainWindow.cpp:184-186` → `PlaybackController.cpp:421-423` → `MpvPlayer.cpp:192-199`。
- **mpv 1.107 参数类型核实：正确。** 本地头文件 `.local-deps/root/usr/include/mpv/client.h:1101-1102` 实际签名：

```c
int mpv_set_property(mpv_handle *ctx, const char *name, mpv_format format,
                     void *data);
```

第 4 参为 `void *`（非常量）。`MpvPlayer.cpp:197-198` 实现为：

```cpp
double value = speed < 0.0 ? 0.0 : speed;
mpv_set_property(impl_->handle, "speed", MPV_FORMAT_DOUBLE, &value);
```

`value` 是具名**非常量左值**，取其地址传给 `void*` 合法；未传临时量地址（如 `&1.0` 或 `&(speed+0)` 之类），与 mpv 1.107 适配要求一致。`initialize()` 中 `wid`（`:122-123`）与 `setVolume()` 中 `volume`（`:188-189`）同样使用具名左值，风格一致。干净构建 RC=0 亦反证该调用在 1.107 头文件下编译通过。

### 5.5 setSpeed 偏差合理性判定

- **偏差事实**：`IMpvPlayer::setSpeed` 实现为带默认空实现的虚函数（`MpvPlayer.hpp:28-29`），而非纯虚。

```cpp
// 倍速控制。提供默认空实现以兼容不关心倍速的播放器桩（tests 禁止改动）。
virtual void setSpeed(double speed) { (void)speed; }
```

- **核实理由是否属实**：读取 `tests/stubs/FakeMpvPlayer.hpp` 全文（68 行），该类继承 `IMpvPlayer` 并覆写 initialize/play/pause/resume/stop/seek/setVolume/positionSec/durationSec/setEndCallback/setErrorCallback，**唯独没有覆写 `setSpeed`**。同时 §4.1 已证明该文件在 `891ae57..HEAD` 零改动。
- **推理**：若将 `setSpeed` 改为纯虚，`FakeMpvPlayer` 将变为抽象类，无法 `std::make_unique<FakeMpvPlayer>()`；`tests/test_qa_playback_controller.cpp` 等测试将编译失败，违反"tests 零改动"边界。
- **判定：合理。** 默认空实现是兼顾"接口向后兼容 + 测试桩不可改"的最小侵入方案；真实播放器 `MpvPlayer` 已正确 override（`MpvPlayer.hpp:48`、`MpvPlayer.cpp:192-199`），倍速功能在实际播放链路上完整可用，不存在"空实现导致功能失效"的风险。默认实现对未覆写的桩静默忽略倍速，不影响任何现有断言。

---

## 6. GUI 冒烟与 .deb 验证

### 6.1 构建产物 GUI 冒烟

命令：`timeout 6 env QT_QPA_PLATFORM=xcb build/kylin/bin/hqvplayer`（先 `source tools/kylin-env.sh`）

真实输出：

```text
read DT file =  "/usr/share/config/themeconfig/token/kdefault-light.css"
read DT file =  "/usr/share/config/themeconfig/token/kdefault-light.css"
QObject::connect(QItemSelectionModel, Unknown): invalid nullptr parameter
NEW_GUI_RC=124
```

**判定：PASS（RC=124 = 事件循环持续运行至超时，无崩溃、无段错误）。**

关于 `QObject::connect(QItemSelectionModel, Unknown): invalid nullptr parameter` 的归因（独立排查，非本轮新增缺陷）：

- 编写最小 Qt 探针 `/tmp/qa_qt_isolate.cpp`（只构造 `QListWidget` / `QFileSystemModel+QSortFilterProxyModel+QTreeView` / `QTabWidget`，并 `show()`），四种模式均**未**复现该警告；
- 从 .deb 解包布局启动时，因 `qt.conf` 将插件路径指向包内 `../lib`，**不再加载麒麟主题插件**，该警告与 `read DT file` 行**同时消失**；
- 结论：警告来自麒麟桌面 Qt 平台主题插件在系统插件路径下的行为，与本次新增的 `DirectoryBrowserWidget` 无关，不构成源码 Bug。

### 6.2 .deb 包内容验证

```text
=== .deb files ===
-rw-r--r-- 1 pompeii pompeii 26189132 12月 7日 19:29 build/package/hqvplayer_0.1.0_amd64.deb

=== dpkg-deb -c 关键行 ===
-rwxr-xr-x root/root    900128 2026-12-07 19:29 ./opt/hqvplayer/bin/hqvplayer
-rw-rw-r-- root/root        25 2026-12-07 19:29 ./opt/hqvplayer/bin/qt.conf
（lib/ 下 Qt5 与 mpv 自包含库同时间戳 19:29）

=== control ===
Package: hqvplayer
Version: 0.1.0
Architecture: amd64
```

**新版本二进制确认：**

```text
sha256sum build/kylin/bin/hqvplayer
  = 71d0cadb2fe02208202d7521fc5a5365fae3281191b70d67d4b86073ce04a554
sha256sum build/package/hqvplayer_0.1.0_amd64/opt/hqvplayer/bin/hqvplayer
  = 71d0cadb2fe02208202d7521fc5a5365fae3281191b70d67d4b86073ce04a554
```

两者哈希完全相同，包内 900128 字节二进制即本次构建产物。

**新功能字符串确认（UTF-8 / UTF-16LE 双编码扫描包内二进制）：**

```text
文件浏览    utf8=True  utf16=False   （QString::fromUtf8 字面量）
播放列表    utf8=True  utf16=True
全屏        utf16=True
加入列表    utf16=True
上级目录    utf16=True
快退 10 秒 / 快进 10 秒  utf16=True
1.25X / 16X              utf16=True
❚❚ 暂停 / ⛶ 退出全屏     utf16=True
打开本地视频 utf8=True / utf16=True
播放结束 / 就绪 / HQvPlayer  utf8=True
```

**判定：PASS。** 包内二进制确为包含六项新功能字符串的新版本。

### 6.3 解包安装布局启动验证

命令（直接以 staging 目录为安装根，注入 LD_LIBRARY_PATH / Qt 插件路径）：

```bash
STAGE=build/package/hqvplayer_0.1.0_amd64/opt/hqvplayer
timeout 6 env QT_QPA_PLATFORM=xcb \
  LD_LIBRARY_PATH="$STAGE/lib" \
  QT_PLUGIN_PATH="$STAGE/lib" \
  QT_QPA_PLATFORM_PLUGIN_PATH="$STAGE/lib/platforms" \
  "$STAGE/bin/hqvplayer"
```

真实输出：

```text
DEB_LAUNCH_RC=124
Non-C locale detected. This is not supported.
Call 'setlocale(LC_NUMERIC, "C");' in your code.
=== ldd staged binary ===
no missing libs
```

**判定：PASS（RC=124，事件循环正常；无缺失动态库）。** `Non-C locale` 行为 mpv 对 `LC_NUMERIC` 的环境提示（自包含 qt.conf 布局下未继承构建环境设置），非崩溃、非本轮新增缺陷；构建树直接启动（§6.1）未出现该行，说明与环境 locale 传递有关。

---

## 7. 核心算法与测试完整性核对

- `src/core/**`、`src/probe/**`、`src/repair/**`：`git diff` 空 + 基线 52 条逐字节一致 → **零改动**。
- `tests/**`（含 `tests/stubs/FakeMpvPlayer.hpp`、`tests/CMakeLists.txt`、6 个工程师测试、6 个 QA 测试）：**零改动**。
- `src/app/PlaybackController.cpp`：仅新增 `positionSec()`（`:417-419`）与 `setSpeed()`（`:421-423`）两个转发方法，未触碰 openFile / 探测 / 修复 / 缓存 / 代理切换逻辑。
- `src/player/MpvPlayer.cpp`：仅新增 `setSpeed()`（`:192-199`）与 mpv 1.107 事件错误适配注释（`:72-74`）；`play/pause/resume/stop/seek/setVolume` 实现未改。
- 12/257 回归在**改动后的同一份源码**上实跑全绿（§3），证明核心算法未被破坏。

---

## 8. 发现的问题清单

### 问题 1（低优先级 · 外观规格偏差 · 归属 Engineer）—— **第 2 轮已修复关闭**

- **描述**：需求色板指定 `hover #9dc0ec`，但第 1 轮时全仓 0 处使用；hover 态实际使用 `#3d5f8a`（选中色）+ `#7aa5d8`（强调色）+ `#334d70`。
- **第 1 轮证据**：`grep -rio '#9dc0ec' src/ui include/xinchuang/ui` → 0；`PlayerControlBar.cpp:42`、`MainWindow.cpp:42`、`DirectoryBrowserWidget.cpp:30`。
- **影响**：仅外观色值规格一致性；hover 反馈客观存在，功能可用性不受影响。
- **修复**：工程师在 `d8f3e71` 补齐 4 处 hover 规则（详见 §12），保留原有 hover 背景色。
- **关闭证据**：第 2 轮 `grep -rn '#9dc0ec' src/ui` → 4 处命中；包内二进制含 UTF-8 `#9dc0ec`；核心回归仍 12/257。
- **状态**：**CLOSED / PASS**，不再阻断交付。

### 观察项（非缺陷，无需修复）

- O1：麒麟系统 Qt 主题插件在构建树启动时打印 `QObject::connect(QItemSelectionModel, Unknown)` 警告；§6.1 已证明与新增代码无关。
- O2：.deb 自包含布局启动打印 mpv `Non-C locale detected`；§6.3 已证明不影响启动与事件循环。
- O3：`README.md` 在 `891ae57..HEAD` 有 89 行新增，来自 `cb75518 docs: 新增 GitHub 仓库 README`，属六项功能之外的文档提交，不在本轮验证范围。

---

## 9. 智能路由判定

> 本节记录第 1 轮判定；最终判定见 §12（第 2 轮后已变为 **NoOne**）。

**第 1 轮判定：`Engineer`**

- 依据：第 1 轮六项功能中 5 项 PASS、1 项"部分满足"；唯一未完全满足项（问题 1）是**源码样式表与给定色板规格不一致**，属源码侧问题，QA 无权修改业务源码（`src/**`、`include/**` 只读），故路由工程师。
- 非 `QA`：无测试代码缺陷。核心回归 12/257 实测全绿，断言与被测行为一致，无需自行修测试。
- 非 `NoOne`（第 1 轮时）：存在 1 项未完全满足的规格项，尚不能判定"全部通过"。
- 轮次流转：第 1 轮完成后路由工程师 → 工程师在 `d8f3e71` 修复 → 第 2 轮定向回归 → 全部通过，2 轮硬上限内结案，不进入第 3 轮。

---

## 10. 未验证项与原因

| 项 | 原因 |
|---|---|
| 真实视频播放的画质 / seek 精度 / 音画同步 | 环境无本地样片（PRD §7 待确认问题 2：样本授权与来源未定），按 P1-03 明确跳过，不伪造结论 |
| mpv `speed` 属性在运行时的实际倍速效果 | 需真实视频 + 可观测播放速率；已静态核实 API 调用链与参数类型正确，且干净构建通过，运行时效果列为未验证 |
| 全屏按钮的视觉切换（分辨率/刷新率） | 已核实 `showFullScreen`/`showNormal` 回调与按钮文字同步代码；GUI 冒烟未做人工点击交互 |
| 目录浏览的鼠标双击 / 拖放实操 | 已核实信号槽连接与过滤逻辑；无自动化 GUI 点击工具，未做真实鼠标事件验证 |
| 系统级 `.deb` 安装（`dpkg -i` 到 `/opt`） | 无 sudo、不写系统目录；已在 staging 解包布局下等效启动验证（§6.3） |
| ARM64 / LoongArch 实机 | PRD §4.4 明确非目标；本轮仅 x86_64 |
| 授权边界（FFmpeg / libmpv LGPL/GPL） | PRD §7 阻断项，属打包前合规评审，非 QA 功能验证范围 |

---

## 11. 结论摘要（第 1 轮，历史记录）

- 独立构建：增量 RC=0；干净目录冷构建 RC=0 且日志含 `DirectoryBrowserWidget.cpp.o` —— **通过**。
- 核心回归：**12 程序 / 257 断言 / 0 失败 / RC=0，实测达成** —— **通过**。
- 边界核对：core / probe / repair / tests 零改动，基线 10 条全为有意修改，FakeMpvPlayer 未改 —— **通过**。
- 六项功能（第 1 轮）：5 PASS + 1 部分满足（hover 色值 `#9dc0ec` 缺失）—— 当时需工程师处理 1 项。
- setSpeed 偏差：**合理**（FakeMpvPlayer 未覆写且不可改，纯虚会破坏测试编译）。
- GUI 冒烟与 .deb：均 RC=124 事件循环正常，包内二进制哈希与构建产物一致、含全部新功能字符串 —— **通过**。
- 第 1 轮智能路由：**Engineer**（已按此路由并完成第 2 轮，见 §12）。

---

## 12. 第 2 轮定向回归（工程师修复后）—— 最终判定

### 12.1 修复内容独立核对

工程师最终提交 `d8f3e71 fix: 补齐灰蓝皮肤 hover 态色值 #9dc0ec`（基于 `c93d02c`）。说明：该修复最初以 `719afca` 提交，后仅 amend 提交信息改为 `d8f3e71`；QA 已逐文件比对确认两次提交的源码 blob 哈希完全一致（`PlayerControlBar.cpp` 328a38d→6a5a186、`MainWindow.cpp` 5505250→3d21a52、`DirectoryBrowserWidget.cpp` dc5c18a→b1647ed），且 `git diff d8f3e71..HEAD -- src include tests` 为空，故第 2 轮实测结论对最终提交继续有效，无需重跑。

修复提交涉及 `docs/qa/QA-REPORT-KYLIN-UI-INCREMENT.md`（本 QA 报告被一并提交）+ 3 个 UI 源文件；**业务源码改动仅 4 行样式表**：

```text
src/ui/DirectoryBrowserWidget.cpp:30  QPushButton:hover { background: #3d5f8a; border-color: #9dc0ec; color: #9dc0ec; }
src/ui/MainWindow.cpp:42              QTabBar::tab:hover:!selected { background: #334d70; color: #9dc0ec; }
src/ui/PlayerControlBar.cpp:42        QPushButton:hover { background: #3d5f8a; border-color: #9dc0ec; color: #9dc0ec; }
src/ui/PlayerControlBar.cpp:57        QComboBox:hover { border-color: #9dc0ec; }
```

`grep -rn '#9dc0ec' src/ui` 实测 4 处命中；原 hover 背景色 `#3d5f8a` / `#334d70` 保留，仅把强调色 `#7aa5d8` 在 hover 态换为规格色 `#9dc0ec` 并补 hover 文字色，未触及任何其他色值。旧色值复查仍为零：

```text
=== old colors residual ===
NONE
```

修复范围符合最小改动原则，未引入新色值或未授权改动。

### 12.2 第 2 轮实测结果

| 验证项 | 命令 / 方法 | 实测结果 | 判定 |
|---|---|---|---|
| 构建 | `source tools/kylin-env.sh && cmake --build build/kylin --parallel` | `R2_BUILD_RC=0`，`[100%] Built target hqvplayer` | PASS |
| 核心回归 | `bash tools/run_core_tests.sh` | `R2_CORE_RC=0`，`测试程序通过 12 个，失败 0 个`；断言数 10+19+16+24+18+15+41+27+36+29+14+8=**257** | PASS |
| GUI 冒烟 | `timeout 6 ... build/kylin/bin/hqvplayer` | `R2_GUI_RC=124`，事件循环正常，无崩溃；主题插件警告同 §6.1，已归因非新代码 | PASS |
| 边界核对 | `git diff --name-only 891ae57..HEAD -- src/core src/probe src/repair tests` | 输出空；`FakeMpvPlayer.hpp` diff 空 | PASS |
| 基线 | `wc -l` + `sha256sum -c` + 逐条与 891ae57 比对 | 两份基线各 62 行且完全一致；`sha256sum -c` 62 条全成功；逐条比对仍恰好 10 条变更（MainWindow.cpp / PlayerControlBar.cpp 条目内容已刷新，仍属这 10 条内；DirectoryBrowserWidget.cpp 原不在基线内），与 git 有意改动吻合 | PASS |
| .deb 重打包 | 比对构建产物与包内二进制哈希 | 两者同为 `362892c0282d7a80b4a6399935e4ba1a4e8b61283620e0febfd36ca23dec6067`，均 900128 字节；`dpkg-deb -f` → hqvplayer / 0.1.0 / amd64；包内二进制含 UTF-8 `#9dc0ec` | PASS |

`.deb` 时间戳 19:45:32，晚于修复后构建产物 19:43:34，确认是修复后的重新打包，非旧包复用。

### 12.3 最终判定

- 六项功能：**全部 PASS**（第 1 轮的唯一部分满足项已修复关闭）。
- 核心回归：第 2 轮再次实测 **12 程序 / 257 断言 / 0 失败 / RC=0**。
- 边界：core / probe / repair / tests 全程零改动；基线 10 条均为有意修改。
- 问题清单：**无残留 FAIL**。观察项 O1 / O2 / O3 维持原判（非缺陷）。
- **智能路由判定：`NoOne`**。2 轮硬上限内结案，不进入第 3 轮。
- 任务状态：QA 任务 #2 可标记 completed；无阻断。
- 未验证项：同 §10（真实样片相关、GUI 交互实操、系统级安装、其他架构、授权边界），原因不变，不伪造结论。
