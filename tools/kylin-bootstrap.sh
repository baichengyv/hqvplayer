#!/usr/bin/env bash
# 银河麒麟本地依赖自举：按 A(g++) / B(cmake) / C(Qt5+libmpv) 阶段下载、解包与校验。
# 全程仅在工作副本内落盘，不写系统目录。
set -euo pipefail

XC_SCRIPT_NAME="bootstrap"
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/kylin-common.sh"

DEPS_LIST="${XC_ROOT}/tools/kylin-deps.list"
STATUS_FILE="${XC_ROOT}/.local-deps/bootstrap-status.txt"

log "========== 银河麒麟依赖自举开始（架构 ${XC_ARCH_LIB}） =========="
[[ -f "${DEPS_LIST}" ]] || { fail "缺少依赖清单 ${DEPS_LIST}"; exit 1; }

# 改动前生成黑名单基线（幂等，已存在则保留）。
snapshot_baseline

read_stage_seeds() {
    local stage="$1"
    local output="${XC_ROOT}/.local-deps/.tmp-stage-${stage}-seeds"
    awk -v stage="[${stage}]" '
        /^\[/ { active = ($0 == stage); next }
        active && $0 !~ /^[[:space:]]*#/ && NF > 0 { print $1 }
    ' "${DEPS_LIST}" > "${output}"
    cat "${output}"
}

run_stage() {
    local stage="$1"
    shift
    local -a seeds=("$@")
    local package_file="${XC_ROOT}/.local-deps/.tmp-stage-${stage}-packages"
    local -a packages=()

    log "阶段${stage} 开始：种子包 ${seeds[*]}"
    if ! resolve_closure "${seeds[@]}" > "${package_file}"; then
        fail "阶段${stage} 依赖闭包解析失败"
        return 1
    fi
    mapfile -t packages < "${package_file}"
    if (( ${#packages[@]} == 0 )); then
        fail "阶段${stage} 依赖闭包为空（apt 源不可用或种子无候选）"
        return 1
    fi
    log "阶段${stage} 闭包解析得到 ${#packages[@]} 个包，明细已写入 bootstrap.log"
    cat "${package_file}" >> "${XC_BOOTSTRAP_LOG}"

    if ! download_stage "${stage}" "${packages[@]}"; then
        log "阶段${stage} 存在下载缺失的包，继续解包已获得者并按 verify_stage 判定"
    fi
    if ! unpack_all; then
        log "阶段${stage} 存在解包失败的包，按 verify_stage 判定"
    fi
    rewrite_pc_files
    fix_absolute_symlinks
    verify_stage "${stage}"
}

read_stage_seeds A > /dev/null
read_stage_seeds B > /dev/null
read_stage_seeds C > /dev/null
declare -a seeds_A=() seeds_B=() seeds_C=()
mapfile -t seeds_A < "${XC_ROOT}/.local-deps/.tmp-stage-A-seeds"
mapfile -t seeds_B < "${XC_ROOT}/.local-deps/.tmp-stage-B-seeds"
mapfile -t seeds_C < "${XC_ROOT}/.local-deps/.tmp-stage-C-seeds"

status_a="FAIL"
status_b="FAIL"
status_c="FAIL"
stage_a_ok=0

if run_stage A "${seeds_A[@]}"; then
    status_a="PASS"
    stage_a_ok=1
else
    fail "阶段A 失败：本地 C++ 编译器未具备，目标 A（257 断言）阻断"
fi
printf 'A=%s\n' "${status_a}" > "${STATUS_FILE}"

# 阶段 B/C 独立失败不使 core 路径失败，但必须逐条记录。
if run_stage B "${seeds_B[@]}"; then
    status_b="PASS"
else
    log "阶段B FAIL：本地 cmake 未具备，A-04 的 CMake 验证需按降级验收记录"
fi
printf 'A=%s\nB=%s\n' "${status_a}" "${status_b}" > "${STATUS_FILE}"

if run_stage C "${seeds_C[@]}"; then
    status_c="PASS"
else
    log "阶段C FAIL：Qt5/libmpv 未具备，GUI 相关验收项全部进未验证清单"
    log "手工获取指引：在可联网机器执行 apt-get download <包名>，将 .deb 放入 ${XC_DEBS_DIR} 后重跑本脚本（sha256 会跳过已完成包）"
fi
printf 'A=%s\nB=%s\nC=%s\n' "${status_a}" "${status_b}" "${status_c}" > "${STATUS_FILE}"

log "========== 自举汇总：阶段A=${status_a} 阶段B=${status_b} 阶段C=${status_c} =========="
if [[ "${stage_a_ok}" -ne 1 ]]; then
    fail "阶段A 失败，整体自举失败"
    exit 1
fi
exit 0
