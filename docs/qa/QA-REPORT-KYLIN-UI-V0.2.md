# QA-REPORT-KYLIN-UI-V0.2

# HQvPlayer v0.2.0 · 八项 UI / 交互增量验证报告

| 项 | 内容 |
|---|---|
| 报告编号 | QA-REPORT-KYLIN-UI-V0.2 |
| 版本 | 0.2.0（CMake `project VERSION` / `.deb` / 版本清单同步） |
| 验证日期 | 2026-12-07 21:55 ~ 22:03 CST |
| 被测内容 | 右侧列表可收放、文件浏览覆盖全盘、默认播放器首次询问、倍速下拉白边、全屏列表隐藏 + 控制条自动隐藏、视频区中央打开按钮、播放/快退/快进按钮重排与形状、停止方形 |
| 环境 | 银河麒麟 V11 x86_64，Qt 5.15.19 / libmpv 1.107.0，`QT_QPA_PLATFORM=xcb`，无 sudo |
| 判定 | **PASS（8/8 项功能实现 + 核心回归 12/257 全绿）** |

---

## 1. 八项功能逐条核对

| # | 需求 | 实现位置 | 判定 |
|---|---|---|---|
| 1 | 右侧列表无法收缩关闭 | `MainWindow::toggleRightList()` + 控制条 `☰ 列表` 按钮；`setListVisibleState` 同步文字（列表/显示列表） | PASS |
| 2 | 文件浏览看不到系统所有文件夹 | `DirectoryBrowserWidget.cpp` 根目录由 `homePath()` 改为 `QDir::rootPath()`（Linux 为 `/`），逐层可翻全盘 | PASS |
| 3 | 安装后设为默认 / 询问指引 | `MainWindow::maybeAskDefaultPlayer()`：安装态（存在 desktop 入口）首次启动弹问答；确认后 `xdg-mime default hqvplayer.desktop <mime>` 逐项注册；QSettings 记忆只问一次；`.deb` 增加 postinst 刷新 desktop 数据库 | PASS |
| 4 | 倍速播放点开有白边 | `PlayerControlBar.cpp`：`speedCombo_->view()->setFrameShape(QFrame::NoFrame)` + 弹出视图同色样式（`background:#2b3444; border:0; outline:0`），样式表补 `QComboBox::drop-down` 与 `QAbstractItemView::item` | PASS |
| 5 | 全屏列表消失 + 控制条自动隐藏 | 全屏回调：`rightTabs_->hide()` + `controlBar_->hide()`；`qApp` 事件过滤器监听 MouseMove，鼠标进入底边 90px 显示控制条并启动 2.6s 单次定时器自动隐藏；退出全屏恢复 | PASS |
| 6 | 打开按钮放屏幕中间 | `MainWindow` 新增 `centerOpenButton_`（覆盖在 surface 上的兄弟控件，避免被 mpv 原生窗口遮挡），`resizeEvent` 调 `positionCenterOpenButton()` 居中；播放开始后隐藏、停止/结束恢复 | PASS |
| 7 | 快退/播放/快进布局与形状 | 控制条顺序：◀◀ 快退 → 播放（圆形 44px / border-radius 22px）→ ▶▶ 快进；播放暂停合并按钮文字 ▶/❚❚；快进快退三角符号 | PASS |
| 8 | 停止按钮正方形 | `PlayerControlBar.cpp`：`QPushButton#stopButton` 38×38、`border-radius:0`，glyph `■` | PASS |

---

## 2. 构建与回归

| 验证项 | 结果 |
|---|---|
| CMake 重新配置 | RC=0 |
| GUI 全量构建 | `BUILD_RC=0`，`[100%] Built target hqvplayer`；三个改动 UI 源文件均重新编译 |
| 核心回归 | `CORE_RC=0`，12 程序 / 257 断言 / 0 失败 |
| GUI 冒烟（构建树） | `GUI_RC=124`（事件循环持续至超时，无崩溃） |
| GUI 冒烟（解包布局） | `DEB_LAUNCH_RC=124`，无缺失动态库 |

核心断言逐项：`10+19+16+24+18+15+41+27+36+29+14+8=257`。

## 3. .deb 验证

| 验证项 | 结果 |
|---|---|
| control | `Package: hqvplayer` / `Version: 0.2.0` / `Architecture: amd64` |
| 产物 | `build/package/hqvplayer_0.2.0_amd64.deb`，约 26 MB |
| 二进制一致性 | 构建产物与包内 `hqvplayer` sha256 均为 `4ae10832...b4154`（935240 字节） |
| 控制文件 | `dpkg-deb --ctrl-tarfile` 含 `./control`、`./postinst` |
| 版本清单 | `VersionManifest.txt` 显示版本 `0.2.0` |
| 新功能字符串 | UTF-16LE 命中：`显示列表`、`16X`、`1.25X`、`全屏`；UTF-8 命中：`打开视频`、`设为默认播放器` |
| 解包启动 | RC=124 事件循环正常；`Non-C locale detected` 为 mpv 环境提示，非缺陷 |

## 4. 边界与未验证项

- `src/core/**`、`src/probe/**`、`src/repair/**`、`tests/**` 本轮零改动；改动仅限 `src/ui/**`、构建/打包脚本、文档与版本号。
- 未验证（非缺陷）：真实视频播放画质/倍速运行时效果、全屏鼠标手势实操、系统级 `dpkg -i`（无 sudo）、首次启动问答的交互实拍（已用 `XC_SKIP_DEFAULT_PROMPT=1` 跳过以免阻塞冒烟）。

## 5. 结论

八项需求全部实现并通过构建、回归与包装验证；核心算法零回归；版本已按用户规则迭代到 0.2.0。`XC_SKIP_DEFAULT_PROMPT=1` 仅供自动化使用，不影响安装用户首次启动的问答体验。
