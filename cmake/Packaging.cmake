# .deb 打包骨架（本轮仅 x86_64 目标；完整打包随 P1）
set(CPACK_PACKAGE_NAME "hqvplayer")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_VENDOR "信创平台")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "HQvPlayer 本地视频播放器")
set(CPACK_PACKAGE_MAINTAINER "信创平台团队")
set(CPACK_GENERATOR "DEB")
set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "amd64")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "/opt/hqvplayer")

# 授权边界：GPL-only 选项开启时阻断打包
if(XC_ENABLE_GPL)
    message(FATAL_ERROR "[packaging] GPL-only 编译选项已开启，授权核对未完成，禁止打包")
endif()

include(CPack)
