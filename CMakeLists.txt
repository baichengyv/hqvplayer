cmake_minimum_required(VERSION 3.16)
project(xinchuang_local_player VERSION 0.7.0 LANGUAGES CXX)

# ===== 强制 C++17 =====
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ===== Qt 自动化（0.6.0 新增）=====
# AUTOMOC：新增的 FramelessWindow / TitleBar / PlayerControlBar / SeekSlider / SidePanel
# 用到 Q_OBJECT 与自定义 signal，必须有 moc；AUTORCC：resources/theme/theme.qss 打包进可执行文件。
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

# 默认不启用任何 GPL-only 编译选项（授权核对为打包阻断项）
option(XC_ENABLE_GPL "启用 GPL-only 组件（打包前需授权核对）" OFF)

# 统一输出目录
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

# 自带库随包分发：BUILD_RPATH / INSTALL_RPATH 统一为 $ORIGIN/../lib
set(CMAKE_BUILD_RPATH "$ORIGIN/../lib")
set(CMAKE_INSTALL_RPATH "$ORIGIN/../lib")
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
set(XC_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/include")

string(TIMESTAMP XC_BUILD_TIMESTAMP "%Y-%m-%d %H:%M:%S")

# ===== 版本清单变量（麒麟适配；唯一产出模板为 cmake/VersionManifest.cmake.in） =====
# 由 tools/kylin-build.sh 通过 -D 注入；单独配置时使用下列保守默认，不伪造版本。
if(NOT DEFINED XC_FFMPEG_VERSION OR XC_FFMPEG_VERSION STREQUAL "")
    set(XC_FFMPEG_VERSION "$ENV{XC_FFMPEG_VERSION}")
endif()
if(XC_FFMPEG_VERSION STREQUAL "")
    set(XC_FFMPEG_VERSION "unknown")
endif()

if(NOT DEFINED XC_FFMPEG_CONFIG OR XC_FFMPEG_CONFIG STREQUAL "")
    set(XC_FFMPEG_CONFIG "$ENV{XC_FFMPEG_CONFIG}")
endif()
if(XC_FFMPEG_CONFIG STREQUAL "")
    set(XC_FFMPEG_CONFIG "unknown")
endif()

if(NOT DEFINED XC_SOURCE_REVISION OR XC_SOURCE_REVISION STREQUAL "")
    set(XC_SOURCE_REVISION "v0.1-P0-MVP-baseline")
    set(XC_SOURCE_REVISION_SOURCE "默认基线标识（工作副本非 git 仓库）")
elseif(NOT DEFINED XC_SOURCE_REVISION_SOURCE OR XC_SOURCE_REVISION_SOURCE STREQUAL "")
    set(XC_SOURCE_REVISION_SOURCE "外部 -D 注入")
endif()

# ===== CORE：纯逻辑，零外部依赖 =====
file(GLOB XC_CORE_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/core/*.cpp")
add_library(xc_core STATIC ${XC_CORE_SOURCES})
target_include_directories(xc_core PUBLIC "${XC_INCLUDE_DIR}")
target_compile_features(xc_core PUBLIC cxx_std_17)

# ===== 外部依赖查找（可选，本机无依赖时自动跳过） =====
include(Dependencies)

# 版本清单追溯：即使 Qt5/libmpv 因兼容原因被禁用，也记录本地解包版本。
# 仅影响 VersionManifest.txt 的文本，不参与任何目标链接。
execute_process(
    COMMAND pkg-config --modversion Qt5Widgets
    OUTPUT_VARIABLE _xc_manifest_qt_version
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(_xc_manifest_qt_version)
    set(Qt5_VERSION "${_xc_manifest_qt_version}")
endif()
execute_process(
    COMMAND pkg-config --modversion mpv
    OUTPUT_VARIABLE _xc_manifest_mpv_version
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(_xc_manifest_mpv_version)
    set(MPV_VERSION "${_xc_manifest_mpv_version}")
endif()

# ===== PROBE =====
file(GLOB XC_PROBE_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/probe/*.cpp")
add_library(xc_probe STATIC ${XC_PROBE_SOURCES})
target_include_directories(xc_probe PUBLIC "${XC_INCLUDE_DIR}")
target_link_libraries(xc_probe PUBLIC xc_core)

# ===== REPAIR =====
file(GLOB XC_REPAIR_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/repair/*.cpp")
add_library(xc_repair STATIC ${XC_REPAIR_SOURCES})
target_include_directories(xc_repair PUBLIC "${XC_INCLUDE_DIR}")
target_link_libraries(xc_repair PUBLIC xc_core)

# ===== PLAYER =====
if(MPV_FOUND)
    file(GLOB XC_PLAYER_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/player/*.cpp")
    add_library(xc_player STATIC ${XC_PLAYER_SOURCES})
    target_include_directories(xc_player PUBLIC "${XC_INCLUDE_DIR}")
    target_include_directories(xc_player PRIVATE ${MPV_INCLUDE_DIRS})
    target_link_libraries(xc_player PUBLIC xc_core PRIVATE ${MPV_LIBRARIES})
else()
    # 缺少 libmpv 时仅保留接口目标，不编译 MpvPlayer.cpp，保证纯逻辑可独立构建。
    add_library(xc_player INTERFACE)
    target_link_libraries(xc_player INTERFACE xc_core)
endif()

# ===== FRAME（抽帧模块：独立新目录，不触碰核心算法黑名单） =====
file(GLOB XC_FRAME_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/frame/*.cpp")
add_library(xc_frame STATIC ${XC_FRAME_SOURCES})
target_include_directories(xc_frame PUBLIC "${XC_INCLUDE_DIR}")
target_compile_features(xc_frame PUBLIC cxx_std_17)

# ===== DAV（监控 .dav 解封装探测：独立新目录，不触碰核心算法黑名单） =====
file(GLOB XC_DAV_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/dav/*.cpp")
add_library(xc_dav STATIC ${XC_DAV_SOURCES})
target_include_directories(xc_dav PUBLIC "${XC_INCLUDE_DIR}")
target_compile_features(xc_dav PUBLIC cxx_std_17)

# ===== VIDEO（软件视频渲染后端：0.5.0 新增，纯 POSIX + C++17，不依赖 Qt/mpv 头文件） =====
# 负责：用随包 ffmpeg 子进程把视频解码成裸 rgb32 帧、按时间戳取帧、丢帧保同步。
find_package(Threads REQUIRED)
file(GLOB XC_VIDEO_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/video/*.cpp")
add_library(xc_video STATIC ${XC_VIDEO_SOURCES})
target_include_directories(xc_video PUBLIC "${XC_INCLUDE_DIR}")
target_compile_features(xc_video PUBLIC cxx_std_17)
target_link_libraries(xc_video PUBLIC xc_core Threads::Threads)

# ===== APP =====
file(GLOB XC_APP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/app/*.cpp")
# main.cpp 是唯一 Qt 入口；MimeRegistrar.cpp 依赖 Qt5（QStandardPaths），
# 二者都不进 xc_app —— 既保证无 Qt5 的降级构建（PRD §5.2）与
# tools/run_core_tests.sh 的纯 g++ 编排层测试不受影响，也让入口层注册逻辑
# 只随 GUI 可执行文件一起编译/链接。
list(REMOVE_ITEM XC_APP_SOURCES
     "${CMAKE_CURRENT_SOURCE_DIR}/src/app/main.cpp"
     "${CMAKE_CURRENT_SOURCE_DIR}/src/app/MimeRegistrar.cpp")
add_library(xc_app STATIC ${XC_APP_SOURCES})
target_include_directories(xc_app PUBLIC "${XC_INCLUDE_DIR}")
target_link_libraries(xc_app PUBLIC xc_core xc_probe xc_repair xc_dav xc_video xc_player Threads::Threads)

# ===== UI（唯一 Qt 依赖区） =====
if(Qt5_FOUND)
    # 0.6.0 新增：UI 层类（无边框窗口 / 标题栏 / 图标工厂 / 进度条 / 侧栏 / 条目代理）
    # 与品牌绘制（LogoArt，纯 QtGui）都归入 xc_ui。
    file(GLOB XC_UI_SOURCES CONFIGURE_DEPENDS
         "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/*.cpp"
         "${CMAKE_CURRENT_SOURCE_DIR}/src/brand/*.cpp")
    # 0.6.0 设计决策 D8：状态提示改为视频区 toast，StatusBar 类不再参与构建。
    # 源文件保留在黑名单基线里（基线必须是 80 条），但已从编译单元中剔除，
    # 保证二进制里没有死代码。
    list(FILTER XC_UI_SOURCES EXCLUDE REGEX "src/ui/StatusBar\\.cpp$")
    # 显式列出新增文件，保证即使 CMake 缓存未重跑 configure 也能收录。
    list(APPEND XC_UI_SOURCES
         "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/DirectoryBrowserWidget.cpp"
         "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/Theme.cpp"
         "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/IconFactory.cpp"
         "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/SeekSlider.cpp"
         "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/TitleBar.cpp"
         "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/FramelessWindow.cpp"
         "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/SidePanel.cpp"
         "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/PlaylistItemDelegate.cpp"
         "${CMAKE_CURRENT_SOURCE_DIR}/src/brand/LogoArt.cpp")
    # 含 Q_OBJECT / 自定义 signal 的头文件必须进 target sources，否则 AUTOMOC
    # 不会为它们生成 moc_*.cpp，链接期表现为 "undefined reference to vtable"。
    list(APPEND XC_UI_SOURCES
         "${CMAKE_CURRENT_SOURCE_DIR}/include/xinchuang/ui/FramelessWindow.hpp"
         "${CMAKE_CURRENT_SOURCE_DIR}/include/xinchuang/ui/TitleBar.hpp"
         "${CMAKE_CURRENT_SOURCE_DIR}/include/xinchuang/ui/PlayerControlBar.hpp"
         "${CMAKE_CURRENT_SOURCE_DIR}/include/xinchuang/ui/SeekSlider.hpp"
         "${CMAKE_CURRENT_SOURCE_DIR}/include/xinchuang/ui/SidePanel.hpp")
    list(REMOVE_DUPLICATES XC_UI_SOURCES)
    add_library(xc_ui STATIC ${XC_UI_SOURCES})
    target_include_directories(xc_ui PUBLIC "${XC_INCLUDE_DIR}")
    target_link_libraries(xc_ui PUBLIC Qt5::Widgets xc_frame xc_video)
    # V10 SP1 兼容构建专用：Qt 5.9 缺少 Qt 5.10 的 functor invokeMethod 重载，
    # 仅对使用该重载的 MainWindow.cpp 注入构建环境回移头；默认构建不受影响。
    if(DEFINED ENV{XC_COMPAT227_SHIM_HEADER} AND EXISTS "$ENV{XC_COMPAT227_SHIM_HEADER}")
        set_source_files_properties(
            "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/MainWindow.cpp"
            PROPERTIES COMPILE_OPTIONS "-include;$ENV{XC_COMPAT227_SHIM_HEADER}")
    endif()
else()
    # 缺少 Qt5 时仅保留接口目标，不编译 src/ui，保证纯逻辑可独立构建。
    add_library(xc_ui INTERFACE)
endif()

# ===== 可执行文件 =====
# 资源（qss / logo svg）只挂在可执行目标上，静态库不引 qrc，避免资源初始化顺序坑；
# 无 Qt 的降级分支完全不引用它（R9）。
set(XC_QRC_FILE "${CMAKE_CURRENT_SOURCE_DIR}/resources/resources.qrc")

if(Qt5_FOUND AND MPV_FOUND)
    add_executable(hqvplayer
        "${CMAKE_CURRENT_SOURCE_DIR}/src/app/main.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/app/MimeRegistrar.cpp"
        "${XC_QRC_FILE}")
    # 版本号双向注入：VersionManifest 用 CMake 变量，用户级注册的标记文件用编译期宏。
    target_compile_definitions(hqvplayer PRIVATE XC_APP_VERSION="${PROJECT_VERSION}")
    target_link_libraries(hqvplayer PRIVATE xc_app xc_ui xc_player Qt5::Widgets ${MPV_LIBRARIES})
    install(TARGETS hqvplayer RUNTIME DESTINATION bin)

    # ===== 拖放自测探针（0.5.2 取证用；不安装、不打包）=====
    # 真实 MainWindow + 真实 PlaybackController 里注入 QDragEnterEvent/QDropEvent，
    # 断言播放列表条目数与是否真的出画，并抓窗口截图留证。
    # 只有 GUI 依赖齐备时才存在，因此无 Qt5 的降级构建与 core 测试完全不受影响。
    add_executable(hqvplayer-dnd-probe
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/qt/dnd_probe.cpp"
        "${XC_QRC_FILE}")
    target_include_directories(hqvplayer-dnd-probe PRIVATE "${XC_INCLUDE_DIR}")
    target_compile_definitions(hqvplayer-dnd-probe
        PRIVATE XC_APP_VERSION="${PROJECT_VERSION}")
    target_link_libraries(hqvplayer-dnd-probe
        PRIVATE xc_app xc_ui xc_player Qt5::Widgets ${MPV_LIBRARIES})
else()
    message(STATUS "[build] 缺少 Qt5 或 libmpv，跳过 GUI 可执行文件；纯逻辑库 xc_core 仍可构建")
endif()

# ===== 桌面图标再生成工具（默认 OFF；只在开发机跑一次，不进包、不参与默认构建）=====
option(XC_BUILD_ICON_TOOL "构建桌面图标再生成工具（tools/gen-icons.sh）" OFF)
if(XC_BUILD_ICON_TOOL AND Qt5_FOUND)
    add_executable(hqvplayer-icon-gen tools/gen-icons/main.cpp src/brand/LogoArt.cpp)
    target_include_directories(hqvplayer-icon-gen PRIVATE "${XC_INCLUDE_DIR}")
    # 只依赖 QtGui：不碰 Widgets，保证在没有窗口系统细节的环境里也能光栅化。
    target_link_libraries(hqvplayer-icon-gen PRIVATE Qt5::Gui)
endif()

# ===== 测试 =====
option(XC_BUILD_TESTS "构建测试" ON)
if(XC_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# ===== 打包与版本清单 =====
include(Packaging)
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/VersionManifest.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/VersionManifest.txt"
    @ONLY
)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/VersionManifest.txt"
        DESTINATION share/hqvplayer)
