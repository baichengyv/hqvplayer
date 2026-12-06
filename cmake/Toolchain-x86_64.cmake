# x86_64 目标工具链配置（本轮唯一交付架构）
# 银河麒麟说明：source tools/kylin-env.sh 后，g++/gcc 由 PATH 解析到本地
# .local-deps/root/usr/bin；cc1plus 由 GCC_EXEC_PREFIX 指向本地 lib/gcc。
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_CXX_COMPILER g++)
set(CMAKE_C_COMPILER gcc)
set(CMAKE_CXX_FLAGS_INIT "-march=x86-64 -mtune=generic")
set(CMAKE_BUILD_RPATH "$ORIGIN/../lib")
set(CMAKE_INSTALL_RPATH "$ORIGIN/../lib")
