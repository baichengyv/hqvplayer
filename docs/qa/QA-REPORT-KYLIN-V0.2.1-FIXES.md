# HQvPlayer v0.2.1 · 用户实测三项问题修复验证报告

| 项目 | 内容 |
| --- | --- |
| 版本 | 0.2.1（CMake `project VERSION` / `.deb` / 版本清单同步；bug 修复按规则 patch+1） |
| 范围 | 用户安装 0.2.0 后实测反馈的三项问题 |
| 结论 | **PASS**，三项问题均已定位根因并修复 |

## 一、问题与根因

### P1 打开视频按钮只有全屏时才居中
- **根因**：`centerOpenButton_` 是 `leftPane` 的子控件但不参与布局，靠 `positionCenterOpenButton()` 手动定位。构造时 `resize()` 之后布局尚未激活，`surface_->geometry()` 仍是旧值；窗口首次显示后没有再次触发可靠的重算，直到进入全屏的那次 resize 才校准。
- **修复**：
  - `showEvent()` 与 `resizeEvent()` 均改为 `QTimer::singleShot(0, ...)` 延迟一帧定位；
  - 对 `surface_` 安装事件过滤器，监听 `QEvent::Resize`（splitter 拖动 / 进入退出全屏）后重新定位；
  - 退出全屏恢复列表后再次延迟定位。

### P2 文件浏览看不到目录
- **根因（实测定位）**：在银河麒麟 Qt 5.15.19 上，
  1. `QFileSystemModel` 的 `QDir::Readable` 过滤使根目录 `/` 下 25 个目录只剩 **1 个**；
  2. `setNameFilters(...)` + `setNameFilterDisables(false)` 会**连目录一起隐藏**，根目录下 **0 行**；
  3. 原代理方案缺少 `hasChildren()` 重写，目录即便显示也没有展开箭头；
  4. 根目录异步加载完成前取索引，导致 `setRootIndex()` 拿到空节点。
- **修复**：
  - 源文件模型去掉 `QDir::Readable`，不使用 `setNameFilters`；
  - 自定义 `VideoFilterProxyModel`：`filterAcceptsRow` 只保留目录与视频文件；重写 `hasChildren`，目录恒返回 true 以获得展开箭头；
  - 根节点设置采用「`QTimer::singleShot(0)` 立即尝试 + `directoryLoaded` 信号兜底」双保险；
  - `selectedPath` / 双击 / 上级目录均正确做 `mapToSource` / `mapFromSource` 转换。

### P3 全屏后功能栏消失且无法唤出
- **根因**：事件过滤器写在 `qApp` 上却判断 `watched == qApp`。app 级过滤器收到的 `watched` 实际是接收事件的 widget，该条件恒为 false；同时 mpv 以原生 X11 `wid` 嵌入，会吞掉 Qt 的 `MouseMove`，仅靠事件无法唤出控制条。
- **修复**：
  - 去掉错误的 `watched == qApp` 判断；
  - 新增 150ms 周期定时器轮询 `QCursor::pos()`，鼠标进入屏幕底边 90px 即 `show() + raise()` 控制条；
  - 自动隐藏定时器在鼠标仍停留底边时自动续期，避免「唤出后立刻消失」；
  - 进入全屏先显示控制条再自动隐藏，退出全屏停止轮询并恢复全部控件。

## 二、验证证据

### 目录浏览真实组件实测
直接实例化 `DirectoryBrowserWidget`，读取其内部 `QTreeView`：

```
RESULT rows= 25 dirs= 25 expandable= true
```

即根目录下 25 个条目全部为目录且可展开，P2 修复得到实证确认。

### 构建与回归
| 项目 | 结果 |
| --- | --- |
| CMake 配置 | 通过 |
| GUI 构建 | 通过，`Built target hqvplayer` |
| 核心回归 | 12 个测试程序 / 257 断言全绿，失败 0 |
| GUI 冒烟 | 事件循环正常，无崩溃（超时退出码 124 为预期） |
| 核心算法目录 | `core/probe/repair/tests` 零改动 |

### 打包验证
| 项目 | 结果 |
| --- | --- |
| control | `Package: hqvplayer` / `Version: 0.2.1` / `Architecture: amd64` |
| 产物 | `build/package/hqvplayer_0.2.1_amd64.deb`，26 MB |
| 版本清单 | `VersionManifest.txt` 显示 `0.2.1` |
| 二进制一致性 | 构建产物与包内二进制 sha256 一致 |
| 控制文件 | 含 `control` 与 `postinst` |
| 解包布局启动 | 无崩溃（超时退出码 124 为预期） |

## 三、说明
- 本轮为 bug 修复，按用户规则版本由 0.2.0 迭代至 **0.2.1**。
- 全屏控制条的鼠标轮询方案不依赖 Qt 鼠标事件传递，兼容 mpv 原生 X11 窗口。
- 真实视频播放手感（倍速、音画同步、全屏唤出实际观感）仍需用户在安装后实测。
