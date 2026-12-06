#!/usr/bin/env bash
# 银河麒麟本地依赖前缀环境变量隔离脚本。
# 必须被 source：source tools/kylin-env.sh
set -euo pipefail

if [[ "${BASH_SOURCE[0]}" == "$0" ]]; then
    echo "[kylin:env] 本脚本必须被 source 才能隔离环境变量。" >&2
    echo "用法：source tools/kylin-env.sh" >&2
    exit 1
fi

XC_SCRIPT_NAME="env"
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/kylin-common.sh"

# ===== 幂等路径前置：先剔除自身注入的片段，再前置 =====
_xc_path_prepend() {
    local variable_name="$1"
    local fragment="$2"
    local current="${!variable_name:-}"
    local -a parts=()
    local part cleaned=""
    IFS=':' read -r -a parts <<< "${current}"
    for part in "${parts[@]}"; do
        [[ "${part}" == "${fragment}" ]] && continue
        cleaned="${cleaned:+${cleaned}:}${part}"
    done
    export "${variable_name}=${fragment}${cleaned:+:${cleaned}}"
}

_xc_path_append() {
    local variable_name="$1"
    local fragment="$2"
    local current="${!variable_name:-}"
    [[ ":${current}:" == *":${fragment}:"* ]] && return 0
    export "${variable_name}=${current:+${current}:}${fragment}"
}

# PATH：本地 bin + Qt 工具目录（AUTOMOC 需要 moc/rcc/uic）
_xc_path_prepend PATH "${XC_DEPS_USR}/bin"
_xc_path_prepend PATH "${XC_DEPS_USR}/${XC_ARCH_LIB}/qt5/bin"
_xc_path_prepend PATH "${XC_DEPS_USR}/lib/qt5/bin"

# CMake / pkg-config / 头文件 / 链接库 / 运行库
_xc_path_prepend CMAKE_PREFIX_PATH "${XC_DEPS_USR}"
_xc_path_prepend PKG_CONFIG_PATH "${XC_DEPS_USR}/${XC_ARCH_LIB}/pkgconfig"
_xc_path_prepend PKG_CONFIG_PATH "${XC_DEPS_USR}/lib/pkgconfig"
_xc_path_prepend PKG_CONFIG_PATH "${XC_DEPS_USR}/share/pkgconfig"
_xc_path_prepend CPLUS_INCLUDE_PATH "${XC_DEPS_USR}/include"
_xc_path_prepend LIBRARY_PATH "${XC_DEPS_USR}/${XC_ARCH_LIB}"
_xc_path_prepend LIBRARY_PATH "${XC_DEPS_USR}/lib"
_xc_path_prepend LD_LIBRARY_PATH "${XC_DEPS_USR}/${XC_ARCH_LIB}"
_xc_path_prepend LD_LIBRARY_PATH "${XC_DEPS_USR}/lib"

# gcc 驱动在解包前缀中查找 cc1plus / crt 起始文件，避免回退系统路径。
if [[ -d "${XC_DEPS_USR}/lib/gcc" ]]; then
    _xc_path_prepend GCC_EXEC_PREFIX "${XC_DEPS_USR}/lib/gcc/"
fi
_xc_path_prepend COMPILER_PATH "${XC_DEPS_USR}/${XC_ARCH_LIB}"

# 编译器与 Qt 平台插件
export CXX="${XC_DEPS_USR}/bin/g++"
export CC="${XC_DEPS_USR}/bin/gcc"
export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-xcb}"
_xc_path_prepend QT_QPA_PLATFORM_PLUGIN_PATH "${XC_DEPS_USR}/${XC_ARCH_LIB}/qt5/plugins/platforms"
_xc_path_prepend QT_PLUGIN_PATH "${XC_DEPS_USR}/${XC_ARCH_LIB}/qt5/plugins"

# 运行时路径注入：优先本地解包二进制，缺失时记录并使用已有系统可执行文件。
_xc_runtime_binary() {
    local name="$1"
    local local_bin="${XC_DEPS_USR}/bin/${name}"
    if [[ -x "${local_bin}" ]]; then
        printf '%s\n' "${local_bin}"
        log "运行时 ${name} 使用本地前缀：${local_bin#"${XC_ROOT}/"}"
    elif [[ -x "/usr/bin/${name}" ]]; then
        printf '%s\n' "/usr/bin/${name}"
        log "运行时 ${name} 本地前缀未解包，使用已有可执行文件 /usr/bin/${name}（阶段 C 未覆盖该包）"
    else
        printf '%s\n' "${name}"
        log "运行时 ${name} 无任何可执行文件，保留裸命令名交由 PATH 解析"
    fi
}

export XC_FFPROBE="$(_xc_runtime_binary ffprobe)"
export XC_FFMPEG="$(_xc_runtime_binary ffmpeg)"
export XC_CACHE_DIR="${XC_CACHE_DIR:-${XDG_CACHE_HOME:-${HOME}/.cache}/hqvplayer/proxy}"

# ===== 三行自检（设计 §2.2） =====
_xc_self_check() {
    local gpp="${XC_DEPS_USR}/bin/g++" cmake_bin="${XC_DEPS_USR}/bin/cmake" resolved version
    local qt_version mpv_version

    if [[ ! -x "${gpp}" ]]; then
        printf '[env] g++        -> 未具备（阶段 A 未执行）；无法隔离 C++ 工具链\n' >&2
        return 1
    fi
    resolved="$(command -v g++ || true)"
    if [[ "${resolved}" != "${gpp}" ]]; then
        printf '[env] g++ 解析到系统路径 %s，违反本地前缀隔离\n' "${resolved}" >&2
        return 1
    fi
    version="$("${gpp}" -dumpversion 2>/dev/null || printf 'unknown')"
    printf '[env] g++        -> %s (%s)\n' "${gpp}" "${version}"

    if [[ -x "${cmake_bin}" ]]; then
        resolved="$(command -v cmake || true)"
        if [[ "${resolved}" != "${cmake_bin}" ]]; then
            printf '[env] cmake 解析到系统路径 %s，违反本地前缀隔离\n' "${resolved}" >&2
            return 1
        fi
        version="$("${cmake_bin}" --version 2>/dev/null | head -1 || printf 'unknown')"
        printf '[env] cmake      -> %s (%s)\n' "${cmake_bin}" "${version}"
    else
        printf '[env] cmake      -> 未具备（阶段 B 未执行，非失败）\n'
    fi

    qt_version="$(pkg-config --modversion Qt5Widgets 2>/dev/null || true)"
    mpv_version="$(pkg-config --modversion mpv 2>/dev/null || true)"
    if [[ -n "${qt_version}" && -n "${mpv_version}" ]]; then
        printf '[env] pkg-config Qt5Widgets -> %s / mpv -> %s\n' "${qt_version}" "${mpv_version}"
    else
        printf '[env] pkg-config Qt5Widgets -> 未解包，阶段 C 未执行 / mpv -> 未解包（非失败）\n'
    fi

    printf '[env] 运行时     -> XC_FFPROBE=%s XC_FFMPEG=%s CACHE=%s QT_QPA_PLATFORM=%s\n' \
        "${XC_FFPROBE}" "${XC_FFMPEG}" "${XC_CACHE_DIR}" "${QT_QPA_PLATFORM}"
}

_xc_self_check
