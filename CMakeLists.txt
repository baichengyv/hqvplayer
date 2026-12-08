cmake_minimum_required(VERSION 3.16)
project(xinchuang_local_player VERSION 0.2.4 LANGUAGES CXX)

# ===== 强制 C++17 =====
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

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

# ===== APP =====
find_package(Threads REQUIRED)
file(GLOB XC_APP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/app/*.cpp")
list(REMOVE_ITEM XC_APP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/app/main.cpp")
add_library(xc_app STATIC ${XC_APP_SOURCES})
target_include_directories(xc_app PUBLIC "${XC_INCLUDE_DIR}")
target_link_libraries(xc_app PUBLIC xc_core xc_probe xc_repair xc_player Threads::Threads)

# ===== UI（唯一 Qt 依赖区） =====
if(Qt5_FOUND)
    file(GLOB XC_UI_SOURCES CONFIGURE_DEPENDS
         "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/*.cpp")
    # 显式列出新增文件，保证即使 CMake 缓存未重跑 configure 也能收录。
    list(APPEND XC_UI_SOURCES
         "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/DirectoryBrowserWidget.cpp")
    list(REMOVE_DUPLICATES XC_UI_SOURCES)
    add_library(xc_ui STATIC ${XC_UI_SOURCES})
    target_include_directories(xc_ui PUBLIC "${XC_INCLUDE_DIR}")
    target_link_libraries(xc_ui PUBLIC Qt5::Widgets)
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
if(Qt5_FOUND AND MPV_FOUND)
    add_executable(hqvplayer "${CMAKE_CURRENT_SOURCE_DIR}/src/app/main.cpp")
    target_link_libraries(hqvplayer PRIVATE xc_app xc_ui xc_player Qt5::Widgets ${MPV_LIBRARIES})
    install(TARGETS hqvplayer RUNTIME DESTINATION bin)
else()
    message(STATUS "[build] 缺少 Qt5 或 libmpv，跳过 GUI 可执行文件；纯逻辑库 xc_core 仍可构建")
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
