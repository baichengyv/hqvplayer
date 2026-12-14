# .dav MIME 用户级自动注册（0.5.1）

> 适用版本：HQvPlayer **0.5.1**（缺陷修复：`.dav` 在银河麒麟 V11 上不被识别为视频文件）
> 关联报告：`docs/qa/QA-REPORT-KYLIN-V0.5.1-MIME.md`
> 关联前序设计：`docs/architecture/软件渲染视频输出.md`（0.5.0 软件渲染视频后端）

## 1. 缺陷现象

银河麒麟 V11（deb 通过 **kare 兼容容器**运行，`dpkg -l` 架构显示 `kare_shadow`）上：

| 操作 | 现象 |
|---|---|
| 文件管理器（peony）双击 `.dav` | 无反应（既不播放，也不报错） |
| 右键 →「打开方式」 | 列表里只有文本编辑器，**看不到 HQvPlayer** |
| 强制用文本编辑器打开 | 报错 |
| `xdg-mime query filetype *.dav` | `application/octet-stream`（不是视频） |
| `gio mime video/x-dav` | 默认程序写着 `hqvplayer.desktop`，但「已注册的应用程序」为**空** |

## 2. 根因（两个独立缺口，缺一不可）

### 缺口 A：`video/x-dav` 这个 MIME 类型在系统里根本没有定义

- `/usr/share/mime/packages/` 下无任何 dav 定义，`/usr/share/mime/globs2` 里也没有 `*.dav`；
- 0.5.0 的包内桌面入口虽然写了 `MimeType=video/x-dav;video/dav;`，但**类型未定义 → 空声明**；
- GLib（`gio` / peony）判定文件类型时先查 globs 与 magic，查不到就退回 `application/octet-stream`，
  于是「按扩展名双击播放」这条链路在第一步就断了。

### 缺口 B：桌面入口只被 kare 导出到 `/opt/kare/usr/share/applications/`

- 该路径出现在 shell 的 `XDG_DATA_DIRS` 里，但 `gio` / peony 实际使用的默认搜索路径是
  `/usr/local/share:/usr/share` + `~/.local/share`；
- 宿主 `/usr/share/applications/` 里**没有** `hqvplayer.desktop`；
- 结果：即使把文件类型手工改成 `video/x-dav`，右键「打开方式」里依然找不到 HQvPlayer。

### 为什么不能靠「装包时写系统目录」解决

kare 兼容容器内的 `/usr/share` 由安装期写入，但：

1. 用户侧无法提权（无 sudo），不能对宿主 `/usr/share` 写入或刷新系统 MIME 缓存；
2. 即使容器内 `postinst` 跑了 `update-mime-database /usr/share/mime`，宿主 GLib 读取的是宿主的
   `/usr/share/mime/mime.cache`，两边缓存不同步；
3. 手工三步（人肉 `update-mime-database`）虽可修好，但换机、重装、改用户都必须重来。

**结论：必须由应用在首次启动时做「用户级」注册，且全程无 root、无弹窗。**
`~/.local/share`、`~/.config` 在 kare 容器内可写且宿主可见（已实测双向可见），
GLib 与桌面环境也都会读取用户级目录，这条路径是唯一无需提权的可靠方案。

## 3. 设计：三件套用户级注册

| # | 产物 | 作用 | 刷新命令 |
|---|---|---|---|
| 1 | `<data>/mime/packages/hqvplayer.xml` | 定义 `video/x-dav`：`*.dav` glob + `DAHUA`/`DHAV` magic | `update-mime-database <data>/mime` |
| 2 | `<data>/applications/hqvplayer.desktop` | 让 GLib/peony 在用户级看到桌面入口 | `update-desktop-database <data>/applications` |
| 3 | `<config>/mimeapps.list`（`[Default Applications]` 段） | 把 `video/x-dav`、`video/dav` 指到 `hqvplayer.desktop` | 无需命令（GLib 直接读） |

其中 `<data>` = `QStandardPaths::GenericDataLocation`（通常 `~/.local/share`），
`<config>` = `QStandardPaths::GenericConfigLocation`（通常 `~/.config`）。**不硬编码路径。**

### 3.1 桌面入口为什么必须改写两行

宿主侧执行环境与容器内不同，直接拷容器里的 `.desktop` 会得到「点了没反应」：

| 键 | 容器内原值 | 用户级必须写成 | 原因 |
|---|---|---|---|
| `Exec` | `hqvplayer %f`（kare 安装时已改写为 `/usr/bin/kare run hqvplayer hqvplayer %f`） | `/usr/bin/kare run hqvplayer hqvplayer %f` | 宿主上并没有 `/opt/hqvplayer/bin/hqvplayer` 这份「裸」路径，必须经 `kare run` 进容器执行 |
| `Icon` | `hqvplayer`（图标名） | `/opt/kare/usr/share/icons/hicolor/scalable/apps/hqvplayer.svg` | 宿主图标主题里没有这个图标名，只有绝对路径可靠 |

`MimeType` 行另外做一次「补齐」：确保 `video/x-dav` 与 `video/dav` 都在列表里，其余类型原样保留。

判定是否处于 kare 部署：`/opt/kare/opt/hqvplayer` 存在且 `/usr/bin/kare` 可执行。
不满足时（原生安装 / 开发机直接跑二进制）保留模板原有 `Exec`，只做 `Icon` 与 `MimeType` 校正。

### 3.2 模板来源与兜底

按优先级读取，读不到就用代码内置模板：

1. `$XDG_DATA_DIRS/*/applications/hqvplayer.desktop`（容器内即 `/opt/kare/usr/share/applications/…`）；
2. `/usr/share/applications/hqvplayer.desktop`（原生安装）；
3. `/opt/kare/usr/share/applications/hqvplayer.desktop`（kare 导出路径兜底）；
4. 内置 `kBuiltinDesktopTemplate`。

内置模板里 `Exec=hqvplayer %f`、`Icon=hqvplayer` 是「规范形态」，由改写逻辑统一升级为宿主可用形态，
避免两处硬编码 kare 路径、使原生安装也保持正确。

### 3.3 mimeapps.list 的读写必须无损

用户现有 `mimeapps.list` 里有 peony（`inode/directory`）、qaxbrowser（`text/html`、
`x-scheme-handler/*`）等条目，**丢了就是事故**。因此实现为「逐行状态机」而非重新生成：

- 只定位 `[Default Applications]` 段，只处理 `video/x-dav`、`video/dav` 两行；
- 已有且值等价（按 `;` 拆分首个元素等于 `hqvplayer.desktop`）→ 一行都不动（含分号写法差异）；
- 缺失 → 插到该段**最后一个非空行之后**，保持「段内容 + 空行 + 下一段」的视觉结构；
- 段不存在 → 在文件末尾追加新段，已有段内容一字不改；
- 其它段（`[Added Associations]` 等）完全不解析、不重写；写盘走 `QSaveFile` 原子替换。

### 3.4 幂等与「不能拖慢启动」

每次启动都要检查，但正常情况必须是「几次小文件读取」的量级：

快速路径条件（全部满足即直接返回，**不写文件、不 fork 外部命令**）：

```
xml 内容 == 期望   ∧   desktop 内容 == 期望   ∧   mimeapps 无需改动
∧  <mime>/video/x-dav.xml 存在且不早于 <mime>/packages/hqvplayer.xml
∧  <applications>/mimeinfo.cache 含 video/x-dav=hqvplayer.desktop
∧  标记文件 <mime>/packages/.hqvplayer-<version> 存在
```

- MIME 缓存是否刷新用「`update-mime-database` 生成的 per-type 文件 `video/x-dav.xml` 存在且
  mtime 不早于源 XML」判定，**O(1)**，不去扫描几百 KB 的 `globs2`；
- 桌面缓存用 `mimeinfo.cache`（几 KB 文本）里的 `video/x-dav=hqvplayer.desktop` 判定；
- 标记文件 `~/.local/share/mime/packages/.hqvplayer-0.5.1` 记录版本与时间，既是幂等证据，
  也让「换版本要重新注册」成为显式行为（版本号进文件名）。

任何一项不满足才进入修复分支：按需写文件 → 按需跑 `update-*` → 写标记。

### 3.5 失败策略：绝不阻塞、绝不弹窗

- 外部命令统一走 `fork/execv`（与 `src/dav/DavFormatDetector.cpp`、`src/video/ChildProcessEnv.cpp` 同一范式），
  `stdout/stderr` 全部重定向到 `/dev/null`；
- PATH 中找不到命令 → 直接返回（连 `fork` 都不做），静默跳过；
- 子进程最多等 5 s，超时 `SIGKILL` 并回收，保证启动不被卡死；
- 全流程无 GUI 交互；仅在「确实做了动作或确有失败」时输出**一行** `[app]` 前缀的 `std::cerr` 摘要；
- 整个函数体包在 `try/catch(...)` 里，任何异常都只留一行日志，后台注册失败不影响播放。

## 4. 代码结构

```
include/xinchuang/app/MimeRegistrar.hpp   接口：MimeRegistrationReport / ensureDavMimeRegistered()
src/app/MimeRegistrar.cpp                 实现（Qt Core + POSIX，无新依赖）
src/app/main.cpp                          QApplication 构造 + setApplicationName 之后调用一次
```

### 4.1 为什么 `MimeRegistrar.cpp` 不放进 `xc_app` 静态库

它依赖 Qt5（`QStandardPaths` / `QSaveFile`），而 `xc_app` 在两种场景下必须**不带 Qt**编译：

1. `XC_DISABLE_QT5=ON` 的降级构建路径（PRD §5.2，无 Qt 头文件也会编译 `xc_app`）；
2. `tools/run_core_tests.sh` 用裸 `g++` 编译 `src/app/*.cpp`（排除 `main.cpp`）跑编排层集成测试。

因此 CMake 把它从 `xc_app` 的 glob 中 `REMOVE_ITEM`，改为与 `main.cpp` 一起直接编进
`hqvplayer` 可执行文件；`run_core_tests.sh` 同步排除该文件（两处规则一一对应，已在注释中交叉引用）。
这样入口层注册逻辑与 GUI 目标同生共死，降级构建与核心回归都不受影响。

### 4.2 调用时序

```
QApplication 构造
  └─ QCoreApplication::setApplicationName("hqvplayer")   ← QStandardPaths 依赖应用名
       └─ ensureDavMimeRegistered()                       ← 幂等、静默、不阻塞事件循环
            ├─ 快速路径：全部就绪 → 立即返回
            └─ 修复路径：写 XML/desktop/mimeapps → update-mime-database / update-desktop-database
                 └─ 写标记文件 .hqvplayer-<version>
构造 AppConfig / PlaybackController / MainWindow …
application.exec()
```

放在 `QApplication` 之后是硬要求：`QStandardPaths` 的 `GenericDataLocation`/`GenericConfigLocation`
与用户目录解析都依赖 `QCoreApplication` 实例；放在 `exec()` 之前则保证「用户双击文件」这一路
在第一帧之前就已经把关联修好。

## 5. 与打包的关系（系统级仍然要正确）

运行期用户级注册是「保证可用」的兜底，不是「放弃系统级正确性」。0.5.1 的 `.deb` 同时补齐：

- `usr/share/mime/packages/hqvplayer.xml`：系统级类型定义；
- `DEBIAN/postinst` 增加 `update-mime-database /usr/share/mime`（`|| true` 容错）；
- `usr/share/applications/hqvplayer.desktop` 的 `MimeType` 保持含 `video/x-dav;video/dav`。

这样在**有 root 的原生安装**场景下，装包即完成注册，首次启动走快速路径（什么也不做）；
在**kare 无 root** 场景下，由用户级三件套兜底。两条路径互不冲突：用户级优先于系统级，
且内容判定是幂等的。

## 6. 对比：0.5.0 vs 0.5.1

| 项 | 0.5.0 | 0.5.1 |
|---|---|---|
| `video/x-dav` 类型定义 | 无（系统也未定义）→ `.dav` = `application/octet-stream` | 用户级 XML + `update-mime-database`，`xdg-mime query filetype` = `video/x-dav` |
| 桌面入口可见性 | 仅 `/opt/kare/usr/share/applications/`，peony「打开方式」看不到 | `~/.local/share/applications/hqvplayer.desktop` + 刷新缓存，「打开方式」可见 |
| 默认关联 | `mimeapps.list` 里可能只有 `video/x-dav` 且指向不存在的入口 | `video/x-dav` 与 `video/dav` 双双就位，原有条目零改动 |
| 用户操作成本 | 需手工三步（文档排查） | 首次启动自动完成，无需任何操作 |
| 启动开销 | — | 已注册时只读 5 个小文件；未注册时一次性写 3 个文件 + 2 条外部命令（各数十毫秒） |

## 7. 已知限制

1. **需要「启动过一次」才生效**：注册发生在应用首次启动时。若用户在从未运行过 0.5.1 的情况下
   直接双击 `.dav`，仍然不会成功（这是「无 root、无系统级写入」方案的固有代价）。
   包内 `postinst` 与 `usr/share/mime/packages/` 已尽量把有 root 的场景补上。
2. **文件管理器的类型缓存**：peony 会缓存扩展名 → 类型/关联的映射；若注册前用户曾双击过 `.dav`，
   需要重启文件管理器（或注销重登）才看到新关联。
3. **`Icon` 依赖绝对路径**：容器内图标被 kare 导出到 `/opt/kare/usr/share/icons/...`，
   若未来 kare 改变导出布局，图标会退回桌面入口模板里的图标名（功能不受影响，仅图标可能缺失）。
4. **多用户**：注册是 per-user 的，每个用户首次启动各做一次；共享机器需要每个用户各自启动一次。
5. **不做系统级写入**：不会尝试 `sudo`/`pkexec`，也不修改 `/usr/share`，符合「无 root」约束。

## 8. 自测与验收

完整证据见 `docs/qa/QA-REPORT-KYLIN-V0.5.1-MIME.md`，摘要：

- 模拟全新用户（移走三件套 + 清空 dav 关联）→ 启动交付包 → 三件套被自动创建、内容正确；
- `xdg-mime query filetype *.dav` → `video/x-dav`；`gio mime video/x-dav` → 已注册 `hqvplayer.desktop`；
- `mimeapps.list` 原有 14 行（peony / qaxbrowser / 7 个视频关联）与备份**逐字节一致**；
- `gio open *.dav` 拉起播放器并出画（截图 `docs/qa/screenshots-v0.5.1-mime/`）；
- 第二次启动：日志无 `[app]` 行、标记与缓存 mtime 完全不变 → 未重写文件、未重跑外部命令；
- 核心回归 12 程序 / 257 断言全绿。
