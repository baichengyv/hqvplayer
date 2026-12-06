#!/usr/bin/env bash
# 银河麒麟构建脚本：source 隔离环境 → CMake 配置（含版本清单变量）→ 构建 → 阶段 C 本地库归集。
set -euo pipefail

XC_SCRIPT_NAME="build"
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/kylin-common.sh"
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/kylin-env.sh"

log "========== 银河麒麟构建开始 =========="
snapshot_baseline

# 提交号：非 git 工作副本使用已拍板基线标识；检测到 .git 时取短提交号并标注来源。
revision="v0.1-P0-MVP-baseline"
revision_source="默认基线标识（工作副本非 git 仓库）"
if [[ -d "${XC_ROOT}/.git" ]] && command -v git >/dev/null 2>&1; then
    detected_revision="$(git -C "${XC_ROOT}" rev-parse --short HEAD 2>/dev/null || true)"
    if [[ -n "${detected_revision}" ]]; then
        revision="${detected_revision}"
        revision_source="git rev-parse --short HEAD（检测到 .git）"
    fi
fi
log "提交号取值：${revision}（来源：${revision_source}）"

ffmpeg_version="unknown"
ffmpeg_config="unknown"
if command -v ffmpeg >/dev/null 2>&1; then
    ffmpeg_banner="$(ffmpeg -version 2>/dev/null | head -1 || true)"
    if [[ "${ffmpeg_banner}" =~ version[[:space:]]+([^[:space:]]+) ]]; then
        ffmpeg_version="${BASH_REMATCH[1]}"
    fi
    ffmpeg_flags="$(ffmpeg -hide_banner -buildconf 2>/dev/null | grep -E -- '--enable-(gpl|nonfree|lgpl|shared|static)' | head -8 | tr '\n' ' ' || true)"
    if [[ -n "$(printf '%s' "${ffmpeg_flags}" | tr -d '[:space:]')" ]]; then
        ffmpeg_config="${ffmpeg_flags}"
    fi
fi
log "FFmpeg 版本=${ffmpeg_version}；编译选项=${ffmpeg_config}"

cmake_bin="$(command -v cmake || true)"
if [[ -z "${cmake_bin}" ]]; then
    log "阶段B 未具备本地 cmake，跳过 CMake 配置与构建（按降级验收记录，不伪造通过）"
    exit 0
fi

configure_cmake() {
    cmake \
        -S "${XC_ROOT}" \
        -B "${XC_BUILD_DIR}" \
        -DCMAKE_TOOLCHAIN_FILE="${XC_ROOT}/cmake/Toolchain-x86_64.cmake" \
        -DXC_BUILD_TESTS=ON \
        -DXC_FFMPEG_VERSION="${ffmpeg_version}" \
        -DXC_FFMPEG_CONFIG="${ffmpeg_config}" \
        -DXC_SOURCE_REVISION="${revision}" \
        -DXC_SOURCE_REVISION_SOURCE="${revision_source}" \
        "$@"
}

# 先按依赖齐备尝试全量构建；若本地头文件与基线源码不兼容，回退到既有
# INTERFACE 降级分支（只改 CMake 开关，不改业务源码），并明确记录原因。
configure_cmake -DXC_DISABLE_QT5=OFF -DXC_DISABLE_MPV=OFF
full_build_log="${XC_BUILD_DIR}/build-full.log"
full_build_rc=0
cmake --build "${XC_BUILD_DIR}" --parallel > "${full_build_log}" 2>&1 || full_build_rc=$?
if [[ "${full_build_rc}" -eq 0 ]]; then
    log "全量构建（含 GUI 目标）成功"
else
    log "全量构建失败（退出码 ${full_build_rc}），回退到 INTERFACE 降级路径；原因摘录："
    sed -n '1,40p' "${full_build_log}" >&2 || true
    fallback_note="${XC_BUILD_DIR}/build-fallback.txt"
    : > "${fallback_note}"
    printf '银河麒麟 GUI 全量构建失败，按 PRD §5.2 降级验收处理。\n' >> "${fallback_note}"
    printf '完整编译日志：%s\n' "${full_build_log}" >> "${fallback_note}"
    printf '失败摘录（前 40 行）：\n' >> "${fallback_note}"
    sed -n '1,40p' "${full_build_log}" >> "${fallback_note}"
    configure_cmake -DXC_DISABLE_QT5=ON -DXC_DISABLE_MPV=ON
    degrade_build_log="${XC_BUILD_DIR}/build-degrade.log"
    degrade_build_rc=0
    cmake --build "${XC_BUILD_DIR}" --parallel > "${degrade_build_log}" 2>&1 || degrade_build_rc=$?
    if [[ "${degrade_build_rc}" -ne 0 ]]; then
        fail "降级构建仍失败（退出码 ${degrade_build_rc}），详见 ${degrade_build_log}"
        sed -n '1,40p' "${degrade_build_log}" >&2 || true
        exit 1
    fi
    log "降级构建成功：xc_core/xc_app/xc_player(INTERFACE)/xc_ui(INTERFACE)/core-tests，GUI 目标跳过"
fi

core_archive="${XC_BUILD_DIR}/lib/libxc_core.a"
if [[ ! -f "${core_archive}" ]]; then
    fail "构建未产出 xc_core 静态库：${core_archive}"
    exit 1
fi
log "构建产出 xc_core：${core_archive#"${XC_ROOT}/"}"

# 阶段 C 齐备时归集本地共享库到 $ORIGIN/../lib 可解析的位置。
qt_version="$(pkg-config --modversion Qt5Widgets 2>/dev/null || true)"
mpv_version="$(pkg-config --modversion mpv 2>/dev/null || true)"
if [[ -n "${qt_version}" && -n "${mpv_version}" ]]; then
    mkdir -p "${XC_BUILD_DIR}/lib" "${XC_BUILD_DIR}/lib/platforms"
    library_list="${XC_ROOT}/.local-deps/.tmp-build-libs"
    : > "${library_list}"
    find "${XC_DEPS_USR}/${XC_ARCH_LIB}" "${XC_DEPS_USR}/lib" -type f -o -type l 2>/dev/null \
        | grep -E '/(libQt5[^/]*\.so|libmpv[^/]*\.so|libavcodec[^/]*\.so|libavformat[^/]*\.so|libavutil[^/]*\.so)' \
        > "${library_list}" || true
    copied=0
    while IFS= read -r library; do
        if cp -L "${library}" "${XC_BUILD_DIR}/lib/" 2>/dev/null; then
            copied=$((copied + 1))
        else
            log "本地库复制失败（保留降级路径）：${library}"
        fi
    done < "${library_list}"
    platform_source="${XC_DEPS_USR}/${XC_ARCH_LIB}/qt5/plugins/platforms"
    if [[ -d "${platform_source}" ]]; then
        find "${platform_source}" -type f -name '*.so' -exec cp -L {} "${XC_BUILD_DIR}/lib/platforms/" \; 2>/dev/null || true
    fi
    log "阶段 C 本地库归集完成：${copied} 个共享库复制到 build/kylin/lib/"
else
    log "阶段 C 未齐备（Qt5Widgets='${qt_version}', mpv='${mpv_version}'），跳过本地库归集"
fi

log "========== 银河麒麟构建结束 =========="
exit 0
