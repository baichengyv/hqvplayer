#!/usr/bin/env bash
# 银河麒麟 V10 SP1 兼容构建/打包：用 Ubuntu 18.04(glibc 2.27) 工具链与运行库
# 从同一份源码重新构建 hqvplayer，产出只依赖 GLIBC <= 2.27 的兼容包（版本号由打包脚本决定）。
# 全程非 root；V11 本机 cmake 仅作为构建驱动，不被打进包。
set -euo pipefail

XC_SCRIPT_NAME="compat227-build"
XC_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

COMPAT_ROOT="${XC_ROOT}/.local-deps/compat227/root"
COMPAT_USR="${COMPAT_ROOT}/usr"
COMPAT_LIB="${COMPAT_USR}/lib/x86_64-linux-gnu"
COMPAT_SYSLIB="${COMPAT_ROOT}/lib/x86_64-linux-gnu"
COMPILER_LIBS="${XC_ROOT}/.local-deps/compat227/compiler-libs"

HOST_USR="${XC_ROOT}/.local-deps/root/usr"
HOST_LIB="${HOST_USR}/lib/x86_64-linux-gnu"
CMAKE_BIN="${HOST_USR}/bin/cmake"
BUILD_DIR="${XC_ROOT}/build/kylin-compat227"
GCC_DIR="${COMPAT_USR}/lib/gcc/x86_64-linux-gnu/7"

for required in \
    "${CMAKE_BIN}" "${COMPAT_USR}/bin/g++" "${COMPAT_LIB}/libQt5Core.so.5" \
    "${COMPAT_LIB}/libmpv.so.1" "${COMPILER_LIBS}/libisl.so.19"; do
    if [[ ! -e "${required}" ]]; then
        printf '[compat227] 缺少必要输入：%s（先执行 compat227-bootstrap.sh）\n' "${required}" >&2
        exit 1
    fi
done

mkdir -p "${BUILD_DIR}/lib/platforms" "${COMPILER_LIBS}"

# 关键隔离：LD_LIBRARY_PATH 不能包含 bionic 的 /lib(libc-2.27.so) 与
# bionic 的 libstdc++.so.6，否则 V11 的 cmake/coreutils 会因 GLIBCXX_3.4.30 缺失而崩。
# 只暴露 cc1plus 真正缺的 libisl.so.19 + 宿主机本地前缀库。
export LD_LIBRARY_PATH="${COMPILER_LIBS}:${HOST_LIB}:${HOST_USR}/lib"
export PATH="${COMPAT_USR}/bin:${COMPAT_LIB}/qt5/bin:${HOST_USR}/bin:${PATH}"
export GCC_EXEC_PREFIX="${COMPAT_USR}/lib/gcc/"
export COMPILER_PATH="${COMPAT_LIB}"
export LIBRARY_PATH="${COMPAT_LIB}:${COMPAT_SYSLIB}:${COMPAT_USR}/lib:${COMPAT_ROOT}/lib"
# 不设 CPLUS_INCLUDE_PATH：--sysroot 已自动加入 /usr/include 与 multiarch 头文件，
# 额外前置会破坏 libstdc++ 的 #include_next <stdlib.h> 解析顺序。
unset CPLUS_INCLUDE_PATH || true
export CMAKE_PREFIX_PATH="${COMPAT_USR}"
export PKG_CONFIG_PATH="${COMPAT_LIB}/pkgconfig:${COMPAT_USR}/lib/pkgconfig:${COMPAT_USR}/share/pkgconfig"
export CXX="${COMPAT_USR}/bin/g++"
export CC="${COMPAT_USR}/bin/gcc"
export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-xcb}"
export LC_NUMERIC=C
# 只对 MainWindow.cpp 生效的 Qt 5.9 -> 5.10 invokeMethod 回移头。
export XC_COMPAT227_SHIM_HEADER="${COMPAT_USR}/include/x86_64-linux-gnu/qt5/QtCore/compat227_invoke_impl.h"

# 提交号 / FFmpeg 版本写入 VersionManifest（与 kylin-build.sh 口径一致）
revision="unknown"
if [[ -d "${XC_ROOT}/.git" ]]; then
    revision="$(git -C "${XC_ROOT}" rev-parse --short HEAD 2>/dev/null || printf 'unknown')"
fi
# bionic 未安装 libav*-dev，因此没有 .pc 文件；版本取自随包 FFmpeg 3.4.2 的 deb 包名。
ffmpeg_version="7:3.4.2-2"
ffmpeg_config="Ubuntu 18.04 bionic 预编译包（--enable-gpl --enable-libx264 --enable-libx265 --enable-shared；需按 GPL 边界核对）"

printf '[compat227] 配置 CMake（sysroot=%s）\n' "${COMPAT_ROOT}"
"${CMAKE_BIN}" \
    -S "${XC_ROOT}" \
    -B "${BUILD_DIR}" \
    -DCMAKE_TOOLCHAIN_FILE="${XC_ROOT}/cmake/Toolchain-x86_64.cmake" \
    -DCMAKE_CXX_COMPILER="${COMPAT_USR}/bin/g++" \
    -DCMAKE_C_COMPILER="${COMPAT_USR}/bin/gcc" \
    -DCMAKE_SYSROOT="${COMPAT_ROOT}" \
    -DCMAKE_CXX_FLAGS="-B${GCC_DIR}/" \
    -DCMAKE_C_FLAGS="-B${GCC_DIR}/" \
    -DCMAKE_EXE_LINKER_FLAGS="-Wl,-rpath-link,${COMPAT_LIB} -Wl,-rpath-link,${COMPAT_SYSLIB} -Wl,--allow-shlib-undefined" \
    -DXC_BUILD_TESTS=ON \
    -DXC_FFMPEG_VERSION="${ffmpeg_version}" \
    -DXC_FFMPEG_CONFIG="${ffmpeg_config}" \
    -DXC_SOURCE_REVISION="${revision}" \
    -DXC_SOURCE_REVISION_SOURCE="git rev-parse --short HEAD（compat227 下游兼容构建）"

printf '[compat227] 编译\n'
# 本机内存约 3.8 GiB，Qt 头文件较重，限制并行度避免编译器被 OOM 杀死。
"${CMAKE_BIN}" --build "${BUILD_DIR}" --parallel 2

GUI_BIN="${BUILD_DIR}/bin/hqvplayer"
if [[ ! -x "${GUI_BIN}" ]]; then
    printf '[compat227] GUI 目标未产出，终止打包\n' >&2
    exit 1
fi

# ---- 归集随包库（与 kylin-build.sh 阶段 C 等价，但源为 compat 前缀）----
lib_list="${XC_ROOT}/.local-deps/compat227/.tmp-build-libs"
find "${COMPAT_LIB}" "${COMPAT_SYSLIB}" "${COMPAT_USR}/lib" -type f -o -type l 2>/dev/null \
    | grep -E '/(libQt5[^/]*\.so|libmpv[^/]*\.so|libavcodec[^/]*\.so|libavformat[^/]*\.so|libavutil[^/]*\.so|libavfilter[^/]*\.so|libavdevice[^/]*\.so|libswscale[^/]*\.so|libswresample[^/]*\.so)' \
    > "${lib_list}" || true
copied=0
while IFS= read -r library; do
    [[ -z "${library}" ]] && continue
    cp -L "${library}" "${BUILD_DIR}/lib/" 2>/dev/null && copied=$((copied + 1)) || true
done < "${lib_list}"
printf '[compat227] 归集共享库 %s 个\n' "${copied}"

platform_source="${COMPAT_LIB}/qt5/plugins/platforms"
if [[ -d "${platform_source}" ]]; then
    find "${platform_source}" -maxdepth 1 -type f -name '*.so' \
        -exec cp -L {} "${BUILD_DIR}/lib/platforms/" \; 2>/dev/null || true
fi
if [[ ! -f "${BUILD_DIR}/lib/platforms/libqxcb.so" ]]; then
    printf '[compat227] 缺少 libqxcb.so，终止打包\n' >&2
    exit 1
fi

# ---- 补齐 bionic 运行库闭包 ----
# Qt5 5.9 / libmpv 0.27 / FFmpeg 3.4 依赖若干 V11 系统已不再提供的旧 SO
# （libjpeg.so.8、libicu*.so.60、libx264.so.152 等）。反复 ldd 找出缺失项，
# 从 compat 前缀复制到 build/lib，随包分发；glibc/libstdc++ 由目标系统提供，
# 严禁打包。
printf '[compat227] 收集 bionic 运行库闭包\n'
for _iter in 1 2 3 4 5; do
    missing_file="${XC_ROOT}/.local-deps/compat227/.tmp-missing-libs"
    : > "${missing_file}"
    for elf in "${BUILD_DIR}/bin/hqvplayer" "${BUILD_DIR}/bin"/ffprobe "${BUILD_DIR}/bin"/ffmpeg; do
        [[ -f "${elf}" ]] || continue
        LD_LIBRARY_PATH="${BUILD_DIR}/lib" ldd "${elf}" 2>/dev/null \
            | grep 'not found' | awk '{print $1}' >> "${missing_file}" || true
    done
    for elf in "${BUILD_DIR}/lib"/*.so* "${BUILD_DIR}/lib/platforms"/*.so; do
        [[ -f "${elf}" ]] || continue
        LD_LIBRARY_PATH="${BUILD_DIR}/lib:${BUILD_DIR}/lib/platforms" ldd "${elf}" 2>/dev/null \
            | grep 'not found' | awk '{print $1}' >> "${missing_file}" || true
    done
    sort -u "${missing_file}" -o "${missing_file}"
    [[ -s "${missing_file}" ]] || break
    added=0
    while IFS= read -r libname; do
        [[ -z "${libname}" ]] && continue
        case "${libname}" in
            libc.so*|libm.so*|libpthread.so*|libdl.so*|librt.so*|libgcc_s.so*|libstdc++.so*|ld-linux*|linux-vdso.so*|libnss_*|libresolv.so*|libcrypt.so*|libutil.so*|libanl.so*|libBrokenLocale.so*|libcidn.so*|libthread_db.so*|libmvec.so*|libnsl.so*)
                continue
                ;;
        esac
        source_lib=""
        for source_dir in "${COMPAT_LIB}" "${COMPAT_SYSLIB}" "${COMPAT_USR}/lib"; do
            if [[ -e "${source_dir}/${libname}" ]]; then
                source_lib="${source_dir}/${libname}"
                break
            fi
        done
        if [[ -n "${source_lib}" ]] && cp -L "${source_lib}" "${BUILD_DIR}/lib/" 2>/dev/null; then
            added=$((added + 1))
        fi
    done < "${missing_file}"
    printf '[compat227] 闭包轮次 %s：补齐 %s 个运行库\n' "${_iter}" "${added}"
    [[ "${added}" -eq 0 ]] && break
done

# ---- 打包：复用权威打包脚本，仅通过路径锚点环境切换依赖前缀/构建目录 ----
printf '[compat227] 开始打包（版本由 kylin-package.sh 决定）\n'
export XC_DEPS_ROOT="${COMPAT_ROOT}"
export XC_BUILD_DIR="${BUILD_DIR}"
bash "${XC_ROOT}/tools/kylin-package.sh"

printf '[compat227] 完成\n'
