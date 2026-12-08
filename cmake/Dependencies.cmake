# 外部依赖查找（可选模式：本机无依赖时构建仍可配置成功）
# 统一约定：随包依赖放在安装根的 lib/，RUNPATH = $ORIGIN/../lib
# 银河麒麟适配：本地前缀优先、系统回退，任何缺失只降级不 FATAL_ERROR。

# 本地依赖前缀由 kylin-env.sh 导出；未 source 时用工作副本默认位置仅用于状态判定。
set(_xc_local_usr "$ENV{XC_DEPS_USR}")
if(_xc_local_usr STREQUAL "")
    set(_xc_local_usr "${CMAKE_CURRENT_SOURCE_DIR}/.local-deps/root/usr")
endif()

# 前置守卫：若本地 Qt5Config.cmake 已解包但 libQt5Core.so 尚未解包，
# Qt5Config.cmake 会直接 FATAL_ERROR；此时跳过查找，进入 INTERFACE 降级路径。
file(GLOB _xc_local_qt5_configs "${_xc_local_usr}/lib/*/cmake/Qt5/Qt5Config.cmake")
file(GLOB _xc_local_qt5_core_libs "${_xc_local_usr}/lib/*/libQt5Core.so*")
# 故障回退开关：本地头文件与基线源码不兼容时由 kylin-build.sh 显式打开，
# 使配置进入既有 INTERFACE 降级分支，不修改任何业务源码。
option(XC_DISABLE_QT5 "禁用 Qt5 查找（GUI 源码与本地 Qt 头文件不兼容时回退）" OFF)
option(XC_DISABLE_MPV "禁用 libmpv 查找（GUI 源码与本地 mpv 头文件不兼容时回退）" OFF)

set(_xc_qt5_precheck_ok TRUE)
set(_xc_qt5_missing_reason "find_package Qt5 QUIET 未命中，进入 INTERFACE 降级")
if(XC_DISABLE_QT5)
    set(_xc_qt5_precheck_ok FALSE)
    set(_xc_qt5_missing_reason "XC_DISABLE_QT5=ON（本地 Qt 头文件与基线源码不兼容，按 PRD §5.2 降级）")
elseif(_xc_local_qt5_configs AND NOT _xc_local_qt5_core_libs)
    set(_xc_qt5_precheck_ok FALSE)
    set(_xc_qt5_missing_reason "本地 Qt5Config 存在但 libQt5Core.so 未解包，进入 INTERFACE 降级")
endif()
if(NOT _xc_qt5_precheck_ok)
    # find_package 会缓存 Qt5_FOUND；回退时必须显式清除，避免沿用上次配置结果。
    set(Qt5_FOUND FALSE)
    message(STATUS "[deps] ${_xc_qt5_missing_reason}")
endif()

if(_xc_qt5_precheck_ok)
    # 5.9 为 Ubuntu 18.04 / 银河麒麟 V10 SP1 自带 Qt 版本；5.15 等高版本仍是向下兼容的超集。
find_package(Qt5 5.9 COMPONENTS Core Gui Widgets QUIET)
endif()
if(Qt5_FOUND)
    message(STATUS "[deps] 找到 Qt5 ${Qt5_VERSION}")
    set(CMAKE_AUTOMOC ON)
    set(_xc_qt5_status "SYSTEM")
    if(Qt5_DIR)
        string(FIND "${Qt5_DIR}" "${_xc_local_usr}" _xc_qt5_index)
        if(_xc_qt5_index EQUAL 0)
            set(_xc_qt5_status "LOCAL(${_xc_local_usr})")
        endif()
    endif()
else()
    message(STATUS "[deps] 未找到 Qt5，跳过 UI 可执行文件构建")
    set(_xc_qt5_status "MISSING（${_xc_qt5_missing_reason}）")
endif()

if(NOT XC_DISABLE_MPV)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(MPV QUIET mpv)
    endif()
endif()
if(XC_DISABLE_MPV)
    # pkg_check_modules 会缓存 MPV_FOUND；回退时必须显式清除。
    set(MPV_FOUND FALSE)
    set(MPV_VERSION "")
    set(MPV_LIBRARIES "")
    set(MPV_INCLUDE_DIRS "")
    set(MPV_LIBRARY_DIRS "")
    set(_xc_mpv_status "MISSING（XC_DISABLE_MPV=ON：本地 mpv 头文件与基线源码不兼容，按 PRD §5.2 降级）")
elseif(MPV_FOUND)
    message(STATUS "[deps] 找到 libmpv ${MPV_VERSION}")
    set(_xc_mpv_status "SYSTEM")
    foreach(_xc_dir IN LISTS MPV_LIBRARY_DIRS)
        string(FIND "${_xc_dir}" "${_xc_local_usr}" _xc_mpv_index)
        if(_xc_mpv_index EQUAL 0)
            set(_xc_mpv_status "LOCAL(${_xc_local_usr})")
        endif()
    endforeach()
else()
    message(STATUS "[deps] 未找到 libmpv，跳过播放器链接")
    set(_xc_mpv_status "MISSING（pkg_check_modules mpv QUIET 未命中，进入 INTERFACE 降级）")
endif()

message(STATUS "[deps] Qt5   : ${_xc_qt5_status}")
message(STATUS "[deps] libmpv: ${_xc_mpv_status}")
message(STATUS "[deps] 版本清单输入：FFmpeg=${XC_FFMPEG_VERSION} 提交号=${XC_SOURCE_REVISION}")

set(CMAKE_BUILD_RPATH "$ORIGIN/../lib")
set(CMAKE_INSTALL_RPATH "$ORIGIN/../lib")
