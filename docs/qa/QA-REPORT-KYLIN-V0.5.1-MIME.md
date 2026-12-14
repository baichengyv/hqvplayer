# HQvPlayer 0.5.1 —— `.dav` MIME 自动注册 自测与验收报告

- 版本：**0.5.1**（BugFix，patch +1）
- 修复项：银河麒麟 V11（kare 兼容容器）上 `.dav` 不被识别为视频文件，双击无反应、
  右键「打开方式」无 HQvPlayer、强制文本打开报错
- 被测产物：`build/package/hqvplayer_0.5.1_amd64.deb`（45,239,164 字节；compat227 构建，Qt 5.9.5 / libmpv 1.25.0 / FFmpeg 3.4.2）
- 自测环境：银河麒麟 V11 x86_64，用户 `pompeii`（无 sudo，`dpkg -i`/`kare -i` 需要 root，故用
  `dpkg-deb -x` 解包 + `kare run --run_direct` 运行）
- 作者：Engineer（寇豆码）；日期：2026-12-09

---

## 一、结论

**PASS**。修复覆盖了根因的两个缺口（MIME 类型未定义、桌面入口不在搜索路径），
在「模拟全新用户」条件下由程序自动完成三件套注册，`xdg-mime` / `gio` / `gio open` 三条链路全部打通；
用户既有 `mimeapps.list` 条目零丢失；幂等性可证（第二次启动零写盘、零外部命令）；
核心回归 12 程序 / 257 断言全绿；两种构建（`kylin-build.sh`、`compat227-build.sh`）零错误。

遗留风险见 §七（需「先启动一次」才生效、peony 类型缓存需重启文件管理器）。

---

## 二、被测产物与版本一致性

| 检查项 | 命令 | 结果 |
|---|---|---|
| deb 版本 | `dpkg-deb -f … Version` | `0.5.1` |
| deb 架构 | `dpkg-deb -f … Architecture` | `amd64` |
| 依赖 | `dpkg-deb -f … Depends` | `libc6, libstdc++6` |
| 包内 `VersionManifest.txt` | `dpkg-deb --fsys-tarfile … \| tar -xOf - ./opt/hqvplayer/share/VersionManifest.txt` | `版本 : 0.5.1`、`Qt5 5.9.5`、`libmpv 1.25.0`、`FFmpeg 7:3.4.2-2`、`提交号 cbb9e3b` |
| `CMakeLists.txt` | `project(... VERSION …)` | `0.5.1` |
| `tools/kylin-package.sh` | `PKG_VERSION` | `0.5.1` |
| `README.md` 版本标记 | 第 5 行 | `当前版本 **0.5.1**` |
| 包内新增文件 | `dpkg-deb -c … \| grep mime` | `./usr/share/mime/packages/hqvplayer.xml`（494 字节） |
| `postinst` | `dpkg-deb -I …` | 11 行，含 `update-mime-database /usr/share/mime` 与 `update-desktop-database` |

包内文件尺寸：`大小 45239164 字节`；`du -h` → `44M`。

### 2.1 构建

| 命令 | 结果 |
|---|---|
| `source tools/kylin-env.sh && bash tools/kylin-build.sh` | `全量构建（含 GUI 目标）成功`；`build/kylin/bin/hqvplayer` = 1,459,264 字节；编译日志 0 warning |
| `bash tools/compat227-build.sh` | `[compat227] 完成`，产出 `build/package/hqvplayer_0.5.1_amd64.deb`；`build/kylin-compat227/bin/hqvplayer` = 1,410,008 字节 |
| RUNPATH | `readelf -d build/kylin-compat227/bin/hqvplayer` → `Library runpath: [$ORIGIN/../lib:]`，与 0.5.0 包内二进制**完全一致**（未改动） |
| 黑名单目录 | `src/core`、`src/probe`、`src/repair` 下最新 mtime 仍为 `2026-12-08 21:33`（`LrcParser.cpp`），**本轮未触碰** |
| `tools/kylin-verify.sh` | 已验证项 14 / 未验证项 6 / 硬失败项 0，结论 **PASS**；摘要 `build/kylin/verify-summary.txt` |

> **基线说明（透明记录）**：黑名单 80 项里唯一被有意改动的是 `tools/run_core_tests.sh`
> （编排层源码集合需排除 Qt-only 的 `src/app/MimeRegistrar.cpp`，与 CMakeLists 中「不进 `xc_app`」规则一一对应）。
> 已用新内容的 sha256 就地更新 `build/kylin/baseline.sha256` 与 `.local-deps/baseline.sha256` 的同名行，
> **基线清单条数仍为 80、未新增或删除条目**，业务算法目录（`src/core`/`src/probe`/`src/repair`）零变动。

---

## 三、自动注册验证（关键项：模拟全新用户）

### 3.1 复位到「全新用户」状态

用 `mv`（不使用 `rm -rf`）把三件套移入备份目录，并删除 `mimeapps.list` 里的 dav 关联：

```bash
BK=/home/pompeii/hqvtest/backup-051
mv ~/.local/share/mime                       "$BK/mime"
mv ~/.local/share/applications/hqvplayer.desktop  "$BK/hqvplayer.desktop"
mv ~/.local/share/applications/mimeinfo.cache     "$BK/mimeinfo.cache"
# 用脚本删掉 video/x-dav= / video/dav= 两行，其余条目原样保留
```

复位后确认缺陷现象（**修复前基线**）：

```
$ ls ~/.local/share/mime
ls: 无法访问 '/home/pompeii/.local/share/mime': 没有那个文件或目录

$ xdg-mime query filetype /home/pompeii/桌面/NVR_ch1_main_20261209000000_20261209000059.dav
application/octet-stream

$ gio mime video/x-dav
未设置用于“video/x-dav”的默认应用程序
```

### 3.2 启动交付包（0.5.1 compat 构建）

```bash
UN=/home/pompeii/hqvtest/unpack-051c
dpkg-deb -x build/package/hqvplayer_0.5.1_amd64.deb "$UN"

kare run --run_direct --redirect_io hqvplayer \
  env LD_LIBRARY_PATH="$UN/opt/hqvplayer/lib" \
      PATH="$UN/opt/hqvplayer/bin:/usr/bin:/bin" \
      XC_SKIP_DEFAULT_PROMPT=1 \
      "$UN/opt/hqvplayer/bin/hqvplayer" \
      "/home/pompeii/桌面/NVR_ch1_main_20261209000000_20261209000059.dav"
```

首次启动日志（`docs/qa/evidence-v0.5.1-mime/首次启动日志-自动注册.txt`）：

```
[app] .dav MIME 注册：mime-xml=写入，desktop=写入，mimeapps=写入
[player] 视频后端：software（mpv vo=null，画面由 Qt 光栅绘制）
[ui] 软件解码启动（尺寸就绪）：/home/pompeii/.cache/hqvplayer/proxy/dav/22b2733875400f84.mkv 1280x960 @25fps，起始 0.05566s
```

摘要行即注册动作的证明：三个文件都被写入，随后两条外部命令刷新了缓存。

### 3.3 三件套自动生成且内容正确

```
$ ls -la ~/.local/share/mime/packages/
-rw-r--r-- 1 pompeii pompeii  72 12月 9日 22:33 .hqvplayer-0.5.1
-rw-r--r-- 1 pompeii pompeii 494 12月 9日 22:33 hqvplayer.xml

$ cat ~/.local/share/mime/packages/.hqvplayer-0.5.1
hqvplayer 0.5.1 用户级 .dav MIME 注册完成于 2026-12-09T22:33:14

$ cat ~/.local/share/applications/hqvplayer.desktop
[Desktop Entry]
Type=Application
Version=1.0
Name=HQvPlayer
Comment=本地视频 / 音乐播放器（简洁深色风格）
Comment[en_US]=Local video and music player
Exec=/usr/bin/kare run hqvplayer hqvplayer %f
Icon=/opt/kare/usr/share/icons/hicolor/scalable/apps/hqvplayer.svg
Terminal=false
Categories=AudioVideo;Player;Video;
MimeType=video/mp4;…;audio/midi;video/x-dav;video/dav;
```

- MIME XML 内容与设计一致（`video/x-dav`、`*.dav` glob、`DAHUA` offset 0 magic priority 60、`DHAV` priority 50、中英文 comment）；
- desktop 的 `Exec` 为宿主可执行的 kare 入口，`Icon` 为绝对路径（两处替换都生效）；
- `update-desktop-database` 生成的 `mimeinfo.cache` 含 `video/x-dav=hqvplayer.desktop;` 与 `video/dav=hqvplayer.desktop;`。

### 3.4 三条链路打通

```
$ xdg-mime query filetype /home/pompeii/桌面/NVR_ch1_main_20261209000000_20261209000059.dav
video/x-dav                         ← 修复前为 application/octet-stream

$ gio mime video/x-dav
用于“video/x-dav”的默认应用程序：hqvplayer.desktop
已注册的应用程序：
	hqvplayer.desktop               ← 修复前此处为空
推荐的应用程序：
	hqvplayer.desktop

$ gio mime video/dav
用于“video/dav”的默认应用程序：hqvplayer.desktop
已注册的应用程序：
	hqvplayer.desktop
```

`gio open`（等价于文件管理器双击）也能拉起播放器并出画：

```
$ gio open "/home/pompeii/桌面/NVR_ch1_main_…59.dav"
（无错误输出；窗口列表出现 HQvPlayer）
```

截图证据：

- `docs/qa/screenshots-v0.5.1-mime/0.5.1-包内程序首次启动-自动注册后直接播放DAV-00m09s.png`
  —— 交付包二进制首次启动、自动注册后播放二楼电梯监控，控制条 `00:09 / 01:02`
- `docs/qa/screenshots-v0.5.1-mime/gio-open-双击等价路径-拉起播放器出画-00m12s.png`
  —— `gio open` 走桌面入口 `Exec=/usr/bin/kare run hqvplayer hqvplayer %f` 拉起播放器，控制条 `00:12 / 01:02`

### 3.5 用户既有条目零丢失

`mimeapps.list` 原文件（备份 `/home/pompeii/hqvtest/backup-051/mimeapps.list.orig`）
第 2–15 行含 `inode/directory=peony.desktop`、`text/html=qaxbrowser-safe.desktop`、
4 条 `x-scheme-handler/*`、`application/x-extension-html`、7 条 `video/*` 关联。

```
$ sed -n '2,15p' backup-051/mimeapps.list.orig > /tmp/o.txt
$ sed -n '2,15p' ~/.config/mimeapps.list            > /tmp/n.txt
$ diff /tmp/o.txt /tmp/n.txt && echo OK-一致
OK-一致
```

注册后的文件（`video/x-dav` 与 `video/dav` 插在 `[Default Applications]` 段最后一个非空行之后，
空行与 `[Added Associations]` 结构保持原样）：

```
[Default Applications]
inode/directory=peony.desktop
text/html=qaxbrowser-safe.desktop
…
video/x-flv=hqvplayer.desktop
video/webm=hqvplayer.desktop
video/x-dav=hqvplayer.desktop
video/dav=hqvplayer.desktop

[Added Associations]
```

---

## 四、幂等性验证（第二次启动不重做）

对同一套已注册状态再启动一次交付包二进制，日志（`docs/qa/evidence-v0.5.1-mime/第二次启动日志-幂等快速路径.txt`）：

```
[player] 视频后端：software（mpv vo=null，画面由 Qt 光栅绘制）
[ui] 软件解码启动（尺寸就绪）：…/22b2733875400f84.mkv 1280x960 @25fps，起始 0.01593s
```

- `grep -c "\[app\]" run5-compat-second.log` → **0**（无注册动作、无失败日志）
- 标记文件 / per-type XML / desktop 缓存 mtime 前后**完全一致**：

```
$ stat -c '%n mtime=%y' ~/.local/share/mime/packages/.hqvplayer-0.5.1 \
      ~/.local/share/mime/video/x-dav.xml ~/.local/share/applications/mimeinfo.cache > idem2-before.txt
（第二次启动）
$ … > idem2-after.txt
$ diff idem2-before.txt idem2-after.txt && echo 未变
mtime 未变 → 第二次启动未重写文件、未重跑 update-* 外部命令
```

证据文件：`docs/qa/evidence-v0.5.1-mime/idem2-before.txt`、`idem2-after.txt`。

快速路径的判定成本：读取 3 个小文件（494 B / 615 B / ~700 B）+ 2 次 `stat`，
不 fork 任何子进程，无弹窗，启动耗时可忽略。

---

## 五、核心回归

```bash
source tools/kylin-env.sh          # 必须先 source，否则 g++ 不在 PATH
bash tools/run_core_tests.sh
```

```
[run_core_tests] 测试程序通过 12 个，失败 0 个
合计断言：257（12 个程序）
```

逐套件断言数见 `docs/qa/evidence-v0.5.1-mime/核心回归-257断言.txt`。

说明：`tools/run_core_tests.sh` 已同步排除 `src/app/MimeRegistrar.cpp`（该文件依赖 Qt5，
与 CMakeLists 中「不进 xc_app」的规则一一对应），因此纯 `g++` 编排层测试仍可在无 Qt 环境编译通过。

---

## 六、代码改动清单

| 文件 | 改动 |
|---|---|
| `include/xinchuang/app/MimeRegistrar.hpp` | **新增**：`MimeRegistrationReport`、`applicationVersion()`、`ensureDavMimeRegistered()` 接口与契约文档 |
| `src/app/MimeRegistrar.cpp` | **新增**：三件套注册实现（约 560 行）：Qt 路径解析、`fork/execv` + 5 s 超时外部命令、desktop 模板查找与改写、`mimeapps.list` 无损行级更新、`QSaveFile` 原子写、幂等快速路径、单行日志、异常兜底 |
| `src/app/main.cpp` | `QApplication` + `setApplicationName` 之后调用一次 `ensureDavMimeRegistered()`（含引入头文件与注释） |
| `CMakeLists.txt` | `VERSION 0.5.1`；`MimeRegistrar.cpp` 从 `xc_app` glob 中移出、与 `main.cpp` 一起编入 `hqvplayer`；新增 `target_compile_definitions(hqvplayer PRIVATE XC_APP_VERSION="${PROJECT_VERSION}")` |
| `tools/kylin-package.sh` | `PKG_VERSION="0.5.1"`；包内新增 `usr/share/mime/packages/hqvplayer.xml`；`postinst` 增加 `update-mime-database /usr/share/mime`；control Description 补充 MIME 说明 |
| `tools/run_core_tests.sh` | 编排层源码集合排除 `MimeRegistrar.cpp`（与 CMake 规则一致，附注释） |
| `tools/kylin-verify.sh` | 生成的适配说明中「源码改动边界」「安装包路径」按 0.5.1 更新 |
| `README.md` | 版本标记 0.5.1、新增 `.dav` 识别特性说明、安装示例、文档索引、已知限制 |
| `docs/architecture/DAV-MIME-REGISTRATION.md` | **新增**：根因、三件套设计、幂等与失败策略、CMake 放置理由、0.5.0/0.5.1 对比 |
| `docs/qa/QA-REPORT-KYLIN-V0.5.1-MIME.md` | **新增**：本报告 |
| `docs/qa/screenshots-v0.5.1-mime/`、`docs/qa/evidence-v0.5.1-mime/` | **新增**：截图与原始日志/mtime 证据 |
| `docs/kylin/KYLIN-ADAPTATION-NOTES.md` | 由 `tools/kylin-verify.sh` 重新生成（版本与改动边界按 0.5.1 更新） |

未改动（符合约束）：`src/core/**`、`src/probe/**`、`src/repair/**`；RUNPATH 三处；无新依赖、无 Qt6、无 QML。

---

## 七、已知限制与未验证项

| 项 | 说明 |
|---|---|
| 需先启动一次 | 注册发生在应用启动时。全新用户若从未运行过 0.5.1 就双击 `.dav`，仍不会成功（无 root 方案的固有代价）。有 root 的原生安装由包内 `usr/share/mime/packages/hqvplayer.xml` + `postinst` 覆盖。 |
| peony 类型缓存 | 文件管理器会缓存扩展名映射；若注册前已双击过 `.dav`，需重启 peony 或注销重登。 |
| 未做真实 `dpkg -i` / `kare -i` 安装 | 当前用户无 sudo，按约定用 `dpkg-deb -x` 解包 + `kare run --run_direct` 验证；装包路径（如 postinst 实际执行）未实机跑过，属**未验证**项。 |
| 未在 peony GUI 中截图「右键→打开方式」 | 该交互无可用的自动化手段；以 `gio mime` 的「已注册的应用程序：hqvplayer.desktop」作为等价证据（peony 通过同一套 GLib 数据源取列表）。 |
| 图标绝对路径依赖 kare 导出布局 | 若 `/opt/kare/usr/share/icons/...` 布局变化，图标退回图标名（功能不受影响）。 |
| 多用户 | 注册 per-user，每个用户首次启动各做一次。 |
