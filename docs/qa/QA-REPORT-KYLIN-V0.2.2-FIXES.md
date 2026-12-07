# HQvPlayer v0.2.2 · 全屏状态栏隐藏修复验证报告

| 项目 | 内容 |
| --- | --- |
| 版本 | 0.2.2（0.2.1 的 bug 修复，按规则 patch+1） |
| 问题 | 用户实测：进入全屏后最下方「就绪」状态栏仍然显示 |
| 结论 | **PASS** |

## 修复内容
- `MainWindow` 全屏切换回调补充状态栏显隐控制：
  - 进入全屏：`statusBar()->hide()`，与右侧列表、控制条一同让出画面；
  - 退出全屏：`statusBar()->show()`，恢复正常窗口布局。
- 状态栏隐藏后中央视频区随之变大，`surface` 的 Resize 监听会重新定位中央打开按钮，无需额外处理。

## 验证结果
| 项目 | 结果 |
| --- | --- |
| CMake 配置 / GUI 构建 | 通过，`Built target hqvplayer` |
| 核心回归 | 12 个测试程序 / 257 断言全绿，失败 0 |
| 版本清单 | `VersionManifest.txt` 显示 `0.2.2` |
| 打包 | `hqvplayer_0.2.2_amd64.deb`，26 MB |
| control | `Package: hqvplayer` / `Version: 0.2.2` / `Architecture: amd64` |
| 二进制一致性 | 构建产物与包内二进制 sha256 一致 |
| 解包布局启动 | 无崩溃（超时退出码 124 为预期） |
| 核心算法目录 | `core/probe/repair/tests` 零改动 |
