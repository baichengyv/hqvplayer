#pragma once

#include <string>
#include <vector>

namespace xc::app {

// .dav MIME 注册的执行结果。仅用于日志与自测核对，不参与任何业务分支。
struct MimeRegistrationReport {
    // true 表示检查后一切就绪，本次未写文件、未启动任何外部命令（快速路径）。
    bool alreadyRegistered{false};
    bool mimePackageWritten{false};
    bool desktopEntryWritten{false};
    bool mimeAppsUpdated{false};
    bool mimeDatabaseRefreshed{false};
    bool desktopDatabaseRefreshed{false};
    // 步骤摘要 / 失败原因，逐条字符串，便于日志与自测输出。
    std::vector<std::string> notes;
};

// 编译期注入的应用版本（CMakeLists.txt 的 PROJECT_VERSION），用于标记文件命名。
std::string applicationVersion();

// 确保 .dav 在"当前用户"级别完成三个互补的注册动作，使文件管理器与 xdg/gio 能识别：
//   1) MIME 类型定义 <data>/mime/packages/hqvplayer.xml（video/x-dav，*.dav glob + DAHUA/DHAV magic）
//      + update-mime-database <data>/mime；
//   2) 桌面入口 <data>/applications/hqvplayer.desktop（宿主机可执行的 Exec 与绝对 Icon）
//      + update-desktop-database <data>/applications；
//   3) 默认关联 <config>/mimeapps.list 的 [Default Applications] 段补 video/x-dav 与 video/dav，
//      文件其余条目与段结构原样保留。
//
// 契约（对应 0.5.1 缺陷修复的硬性要求）：
//   * 幂等且轻量：已就绪时只读几个小文件即返回，不执行外部命令；
//   * 不打扰：不弹窗、不阻塞用户；至多输出一行 std::cerr 摘要；
//   * 无异常逃逸：内部吞掉全部异常，任何失败都不影响播放器启动。
//
// 必须在 QApplication 构造且 setApplicationName 之后调用（QStandardPaths 依赖应用名）。
MimeRegistrationReport ensureDavMimeRegistered();

}  // namespace xc::app
