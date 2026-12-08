#!/usr/bin/env bash
# 银河麒麟适配共享函数库。
# 职责：统一路径锚点、日志与失败语义、依赖闭包解析、下载解包、.pc 改写、
#       绝对符号链接修复、阶段校验、黑名单基线快照与系统目录写入静态检查。
# 本文件只被 source，不单独执行。
set -euo pipefail

if [[ "${BASH_SOURCE[0]}" == "$0" ]]; then
    echo "[kylin:common] 本文件是共享函数库，请用 source 引入，不要直接执行。" >&2
    exit 1
fi

# ===== 单一路径锚点（设计 §2.1 / §10.1） =====
XC_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# 允许 compat227 等独立构建前缀通过环境覆盖；默认路径与历史行为完全一致。
XC_DEPS_ROOT="${XC_DEPS_ROOT:-${XC_ROOT}/.local-deps/root}"
XC_DEPS_USR="${XC_DEPS_ROOT}/usr"
XC_DEBS_DIR="${XC_ROOT}/.local-deps/debs"
XC_BUILD_DIR="${XC_BUILD_DIR:-${XC_ROOT}/build/kylin}"
XC_BOOTSTRAP_LOG="${XC_ROOT}/.local-deps/bootstrap.log"

# multiarch 目录由 dpkg 架构推导，避免把 x86_64-linux-gnu 硬编码进各脚本。
_xc_dpkg_arch="$(dpkg --print-architecture 2>/dev/null || printf 'amd64')"
case "${_xc_dpkg_arch}" in
    amd64)              XC_ARCH_LIB="lib/x86_64-linux-gnu" ;;
    arm64|aarch64)      XC_ARCH_LIB="lib/aarch64-linux-gnu" ;;
    loong64|loongarch64) XC_ARCH_LIB="lib/loongarch64-linux-gnu" ;;
    i386)               XC_ARCH_LIB="lib/i386-linux-gnu" ;;
    *)                  XC_ARCH_LIB="lib/${_xc_dpkg_arch}-linux-gnu" ;;
esac

mkdir -p "${XC_ROOT}/.local-deps" "${XC_DEBS_DIR}" "${XC_BUILD_DIR}"
: >> "${XC_BOOTSTRAP_LOG}"

# ===== 日志与失败语义（设计 §10.3） =====
log() {
    local script_name="${XC_SCRIPT_NAME:-common}"
    local message="[kylin:${script_name}] $*"
    printf '%s\n' "${message}" >&2
    printf '%s\n' "${message}" >> "${XC_BOOTSTRAP_LOG}" 2>/dev/null || true
}

fail() {
    log "ERROR: $*"
    return 1
}

# ===== apt 候选与虚拟包判定（带缓存，供 BFS 复用） =====
declare -gA _XC_CANDIDATE_CACHE=()
declare -gA _XC_DOWNLOADABLE_CACHE=()

_xc_has_candidate() {
    local package="$1"
    local key="${package%%:*}"
    key="${key#<}"
    key="${key%>}"
    if [[ -n "${_XC_CANDIDATE_CACHE[$key]+x}" ]]; then
        [[ "${_XC_CANDIDATE_CACHE[$key]}" == "1" ]]
        return $?
    fi
    local candidate
    # awk 不提前 exit，避免 apt-cache 因 SIGPIPE 在 pipefail 下返回非零。
    candidate="$(LC_ALL=C apt-cache policy "${key}" 2>/dev/null | awk '/^[[:space:]]*Candidate:/{if (value == "") value = $2} END {print value}')"
    if [[ -n "${candidate}" && "${candidate}" != "(none)" ]]; then
        _XC_CANDIDATE_CACHE["${key}"]="1"
        return 0
    fi
    _XC_CANDIDATE_CACHE["${key}"]="0"
    return 1
}

_xc_is_downloadable() {
    local package="$1"
    local key="${package%%:*}"
    if [[ -n "${_XC_DOWNLOADABLE_CACHE[$key]+x}" ]]; then
        [[ "${_XC_DOWNLOADABLE_CACHE[$key]}" == "1" ]]
        return $?
    fi
    # 虚拟包没有 Filename: 字段，apt-get download 无法取得它。
    # 先完整读取 apt-cache show 输出再匹配，避免 grep -q 提前退出触发 SIGPIPE。
    local record
    record="$(LC_ALL=C apt-cache show "${key}" 2>/dev/null || true)"
    if [[ -n "$(printf '%s\n' "${record}" | grep '^Filename:' || true)" ]]; then
        _XC_DOWNLOADABLE_CACHE["${key}"]="1"
        return 0
    fi
    _XC_DOWNLOADABLE_CACHE["${key}"]="0"
    return 1
}

# ===== resolve_closure：apt-cache depends BFS 求传递闭包（设计 §2.3） =====
# 输出：排序去重后的包名，一行一个；诊断信息写日志。
resolve_closure() {
    local seeds=("$@")
    local -a queue=()
    declare -gA _XC_CLOSURE_SEEN=()
    local seed

    for seed in "${seeds[@]}"; do
        seed="${seed%%:*}"
        if _xc_has_candidate "${seed}"; then
            if [[ -z "${_XC_CLOSURE_SEEN[$seed]+x}" ]]; then
                _XC_CLOSURE_SEEN["${seed}"]=1
                queue+=("${seed}")
            fi
        else
            log "跳过无 apt 候选的种子包：${seed}"
        fi
    done

    _xc_flush_pending() {
        if [[ -n "${_xc_pending_dep}" ]]; then
            if _xc_has_candidate "${_xc_pending_dep}" && _xc_is_downloadable "${_xc_pending_dep}"; then
                if [[ -z "${_XC_CLOSURE_SEEN[${_xc_pending_dep}]+x}" ]]; then
                    _XC_CLOSURE_SEEN["${_xc_pending_dep}"]=1
                    _xc_queue+=("${_xc_pending_dep}")
                fi
            fi
        fi
        _xc_pending_dep=""
    }

    local index=0 package depends_output line alternative rest name
    while (( index < ${#queue[@]} )); do
        package="${queue[$index]}"
        index=$((index + 1))
        depends_output="$(LC_ALL=C apt-cache depends "${package}" 2>/dev/null || true)"
        _xc_pending_dep=""
        _xc_queue=("${queue[@]}")

        while IFS= read -r line; do
            if [[ ! "${line}" =~ ^[[:space:]]*(\|?)[[:space:]]*(PreDepends|Depends):[[:space:]]*(.*)$ ]]; then
                _xc_flush_pending
                continue
            fi
            alternative="${BASH_REMATCH[1]}"
            rest="${BASH_REMATCH[3]}"
            name="${rest%%[[:space:]]*}"
            name="${name#<}"
            name="${name%>}"
            name="${name%%:*}"
            [[ -n "${name}" && "${name}" != *'<<'* ]] || continue

            if [[ "${alternative}" == "|" ]]; then
                # 备选分支：当前候选不可下载时改用本分支。
                if [[ -z "${_xc_pending_dep}" ]] || ! _xc_is_downloadable "${_xc_pending_dep}"; then
                    _xc_pending_dep="${name}"
                fi
            else
                _xc_flush_pending
                _xc_pending_dep="${name}"
            fi
        done <<< "${depends_output}"
        _xc_flush_pending
        queue=("${_xc_queue[@]}")
    done

    local -a packages=()
    for package in "${!_XC_CLOSURE_SEEN[@]}"; do
        packages+=("${package}")
    done
    if (( ${#packages[@]} > 0 )); then
        printf '%s\n' "${packages[@]}" | LC_ALL=C sort -u
    fi
}

_xc_deb_hash() {
    sha256sum "$1" 2>/dev/null | awk '{print $1}'
}

_xc_deb_is_cached() {
    local deb="$1" manifest="$2"
    local hash
    hash="$(_xc_deb_hash "${deb}")"
    [[ -n "${hash}" ]] || return 1
    grep -qF "${hash}  $(basename "${deb}")" "${manifest}"
}

# ===== download_stage：按阶段下载 .deb，sha256 断点跳过（设计 §2.3-5） =====
download_stage() {
    local stage="$1"
    shift
    local -a packages=("$@")
    local manifest="${XC_ROOT}/.local-deps/deb-sha256.txt"
    : >> "${manifest}"
    local -a missing=()
    local package deb hash count_before=0 count_after=0

    for package in "${packages[@]}"; do
        deb="$(find "${XC_DEBS_DIR}" -maxdepth 1 -type f -name "${package}_*.deb" -print -quit 2>/dev/null || true)"
        if [[ -n "${deb}" ]] && _xc_deb_is_cached "${deb}" "${manifest}"; then
            continue
        fi
        missing+=("${package}")
    done
    count_before="$(find "${XC_DEBS_DIR}" -maxdepth 1 -type f -name '*.deb' 2>/dev/null | wc -l)"

    if (( ${#missing[@]} > 0 )); then
        log "阶段${stage} 下载 ${#missing[@]} 个 .deb 到本地缓存"
        (
            cd "${XC_DEBS_DIR}"
            LC_ALL=C apt-get download "${missing[@]}"
        ) >> "${XC_BOOTSTRAP_LOG}" 2>&1 || log "阶段${stage} apt-get download 返回非零，逐包核对结果"
    fi

    local failed=0
    for package in "${packages[@]}"; do
        deb="$(find "${XC_DEBS_DIR}" -maxdepth 1 -type f -name "${package}_*.deb" -print -quit 2>/dev/null || true)"
        if [[ -z "${deb}" ]]; then
            log "阶段${stage} 下载失败：${package}（无 .deb 落盘）"
            failed=$((failed + 1))
            continue
        fi
        hash="$(_xc_deb_hash "${deb}")"
        if [[ -n "${hash}" ]] && ! grep -qF "${hash}  $(basename "${deb}")" "${manifest}"; then
            printf '%s  %s\n' "${hash}" "$(basename "${deb}")" >> "${manifest}"
        fi
    done
    count_after="$(find "${XC_DEBS_DIR}" -maxdepth 1 -type f -name '*.deb' 2>/dev/null | wc -l)"
    log "阶段${stage} 下载汇总：闭包 ${#packages[@]} 个，新增 .deb $((count_after - count_before)) 个，缺失 ${failed} 个"
    [[ "${failed}" -eq 0 ]]
}

# ===== unpack_all：dpkg-deb -x 解包（设计 §2.4-1） =====
unpack_all() {
    local manifest="${XC_ROOT}/.local-deps/unpacked-sha256.txt"
    local deb_list="${XC_ROOT}/.local-deps/.tmp-deb-list"
    : >> "${manifest}"
    local deb hash rc=0 count=0
    mkdir -p "${XC_DEPS_ROOT}"
    find "${XC_DEBS_DIR}" -maxdepth 1 -type f -name '*.deb' -print0 2>/dev/null | LC_ALL=C sort -z > "${deb_list}"
    while IFS= read -r -d '' deb; do
        hash="$(_xc_deb_hash "${deb}")"
        if [[ -n "${hash}" ]] && grep -qF "${hash}" "${manifest}"; then
            continue
        fi
        # 用 tar -m --no-same-permissions 解包：保留文件内容但不恢复时间戳/模式，
        # 避免在无提权环境对已解包文件执行 utime/chmod 被安全策略拒绝。
        if dpkg-deb --fsys-tarfile "${deb}" | tar -x -m --no-same-owner --no-same-permissions \
                -C "${XC_DEPS_ROOT}" >> "${XC_BOOTSTRAP_LOG}" 2>&1; then
            printf '%s  %s\n' "${hash}" "$(basename "${deb}")" >> "${manifest}"
            count=$((count + 1))
        else
            log "解包失败：$(basename "${deb}")"
            rc=1
        fi
    done < "${deb_list}"
    log "解包完成：本次新解包 ${count} 个 .deb"
    return "${rc}"
}

# ===== rewrite_pc_files：本地前缀改写，幂等（设计 §2.4-2） =====
rewrite_pc_files() {
    local pc before after count=0
    local pc_list="${XC_ROOT}/.local-deps/.tmp-pc-list"
    find "${XC_DEPS_USR}" -type f -name '*.pc' -print0 2>/dev/null > "${pc_list}"
    while IFS= read -r -d '' pc; do
        before="$(_xc_deb_hash "${pc}")"
        # Kylin 源的 .pc 除 prefix=/usr 外还含绝对 libdir/includedir=/usr/...，
        # 若不改写，pkg-config 仍会返回系统路径，导致链接回退系统库。
        sed -i \
            -e "s|^prefix=/usr[[:space:]]*$|prefix=${XC_DEPS_USR}|" \
            -e "s|^prefix=/usr/[[:space:]]*$|prefix=${XC_DEPS_USR}/|" \
            -e 's|^exec_prefix=/usr[[:space:]]*$|exec_prefix=${prefix}|' \
            -e 's|^libdir=/usr/|libdir=${prefix}/|' \
            -e 's|^includedir=/usr/include[[:space:]]*$|includedir=${prefix}/include|' \
            -e 's|^bindir=/usr/bin[[:space:]]*$|bindir=${prefix}/bin|' \
            -e 's|^datadir=/usr/share[[:space:]]*$|datadir=${prefix}/share|' \
            "${pc}" || { log "改写 .pc 失败：${pc}"; return 1; }
        after="$(sha256sum "${pc}" 2>/dev/null | awk '{print $1}')"
        if [[ "${before}" != "${after}" ]]; then
            count=$((count + 1))
            log "改写 .pc 前缀：${pc#"${XC_ROOT}/"}"
        fi
    done < "${pc_list}"
    log ".pc 前缀改写完成：本次改写 ${count} 个（重复执行幂等）"
}

# ===== fix_absolute_symlinks：跨包绝对链接重定向（设计 §2.4-4） =====
fix_absolute_symlinks() {
    local link target rewritten count=0
    local link_list="${XC_ROOT}/.local-deps/.tmp-link-list"
    find "${XC_DEPS_ROOT}" -type l -print0 2>/dev/null > "${link_list}"
    while IFS= read -r -d '' link; do
        target="$(readlink "${link}" 2>/dev/null || true)"
        [[ "${target}" == /* ]] || continue
        # 幂等：已指向本地前缀绝对路径的链接不再二次拼接。
        [[ "${target}" == "${XC_DEPS_ROOT}/"* ]] && continue
        rewritten="${XC_DEPS_ROOT}${target}"
        if [[ -e "${rewritten}" || -L "${rewritten}" ]]; then
            if ln -sfn "${rewritten}" "${link}" 2>/dev/null; then
                count=$((count + 1))
                log "绝对符号链接重定向：${link#"${XC_ROOT}/"} -> ${rewritten#"${XC_ROOT}/"}"
            else
                log "绝对符号链接改写受限，保留原链接：${link#"${XC_ROOT}/"} -> ${target}"
            fi
        else
            log "目标不存在，保留原绝对链接并记录：${link#"${XC_ROOT}/"} -> ${target}"
        fi
    done < "${link_list}"
    log "绝对符号链接检查完成：改写 ${count} 个"
}

# ===== verify_stage：分阶段自检（设计 §5.3） =====
verify_stage() {
    local stage="$1"
    local compiler version cc1plus probe_src probe_bin
    # 解包出的二进制（cmake 等）需本地 LD_LIBRARY_PATH 才能解析 librhash 等库。
    local check_ld="${XC_DEPS_USR}/${XC_ARCH_LIB}:${XC_DEPS_USR}/lib${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
    case "${stage}" in
        A)
            compiler="${XC_DEPS_USR}/bin/g++"
            if [[ ! -x "${compiler}" ]]; then
                fail "阶段A 未产出本地 g++：${compiler}"
                return 1
            fi
            version="$("${compiler}" -dumpversion 2>/dev/null || true)"
            [[ -n "${version}" ]] || { fail "阶段A 本地 g++ 无法执行 -dumpversion"; return 1; }
            cc1plus="$(find "${XC_DEPS_USR}/lib" -type f -name 'cc1plus' -print -quit 2>/dev/null || true)"
            [[ -n "${cc1plus}" ]] || { fail "阶段A 缺少本地 cc1plus，gcc 驱动无法编译 C++"; return 1; }
            probe_src="${XC_ROOT}/.local-deps/gcc-probe.cpp"
            probe_bin="${XC_ROOT}/.local-deps/gcc-probe"
            printf 'int main() { return 0; }\n' > "${probe_src}"
            if ! GCC_EXEC_PREFIX="${XC_DEPS_USR}/lib/gcc/" "${compiler}" -std=c++17 "${probe_src}" -o "${probe_bin}"; then
                fail "阶段A 本地 g++ 冒烟编译失败"
                return 1
            fi
            log "阶段A PASS：本地 g++ ${version}，cc1plus=${cc1plus#"${XC_ROOT}/"}"
            ;;
        B)
            if [[ ! -x "${XC_DEPS_USR}/bin/cmake" ]]; then
                fail "阶段B 未产出本地 cmake：${XC_DEPS_USR}/bin/cmake"
                return 1
            fi
            version="$(LD_LIBRARY_PATH="${check_ld}" "${XC_DEPS_USR}/bin/cmake" --version 2>/dev/null | head -1 || true)"
            [[ -n "${version}" ]] || { fail "阶段B 本地 cmake 无法执行 --version"; return 1; }
            if [[ ! -f "${XC_DEPS_USR}/share/cmake-3.28/Modules/CMake.cmake" ]] &&
               [[ -z "$(find "${XC_DEPS_USR}/share" -maxdepth 3 -type f -name 'CMake.cmake' -print -quit 2>/dev/null || true)" ]]; then
                log "阶段B 警告：未找到本地 cmake-data 模块目录，配置阶段可能受影响"
            fi
            log "阶段B PASS：${version}"
            ;;
        C)
            local local_pc="${XC_DEPS_USR}/${XC_ARCH_LIB}/pkgconfig:${XC_DEPS_USR}/lib/pkgconfig:${XC_DEPS_USR}/share/pkgconfig"
            local qt_version mpv_version
            qt_version="$(LD_LIBRARY_PATH="${check_ld}" PKG_CONFIG_PATH="${local_pc}" pkg-config --modversion Qt5Widgets 2>/dev/null || true)"
            mpv_version="$(LD_LIBRARY_PATH="${check_ld}" PKG_CONFIG_PATH="${local_pc}" pkg-config --modversion mpv 2>/dev/null || true)"
            if [[ -z "${qt_version}" || -z "${mpv_version}" ]]; then
                fail "阶段C 本地 pkg-config 未解析到 Qt5Widgets/mpv（Qt5Widgets='${qt_version}', mpv='${mpv_version}'）"
                return 1
            fi
            local missing_tools=""
            for version in qmake moc rcc uic; do
                if [[ -z "$(find "${XC_DEPS_USR}" -type f -name "${version}" -print -quit 2>/dev/null || true)" ]]; then
                    missing_tools="${missing_tools} ${version}"
                fi
            done
            [[ -z "${missing_tools}" ]] || log "阶段C 警告：未找到 Qt 工具${missing_tools}（AUTOMOC 可能受影响）"
            log "阶段C PASS：Qt5Widgets ${qt_version}，mpv ${mpv_version}"
            ;;
        *)
            fail "未知阶段：${stage}"
            return 1
            ;;
    esac
}

# ===== snapshot_baseline：改动前的黑名单 sha256 快照（设计 §1.2 / §10.5） =====
_xc_baseline_exempt() {
    case "$1" in
        src/app/main.cpp|include/xinchuang/app/AppConfig.hpp) return 0 ;;
        *) return 1 ;;
    esac
}

snapshot_baseline() {
    local force="${1:-0}"
    local primary="${XC_ROOT}/build/kylin/baseline.sha256"
    local mirror="${XC_ROOT}/.local-deps/baseline.sha256"
    if [[ "${force}" != "1" && -f "${primary}" && -f "${mirror}" ]]; then
        log "黑名单基线已存在，保留原有快照（force=1 可强制重建）"
        return 0
    fi
    mkdir -p "$(dirname "${primary}")" "$(dirname "${mirror}")"

    local found_file target_file="${XC_ROOT}/.local-deps/.tmp-baseline-targets"
    local sorted_file="${XC_ROOT}/.local-deps/.tmp-baseline-sorted"
    local directory file
    : > "${target_file}"
    : > "${target_file}.names"
    for directory in \
        include/xinchuang/core include/xinchuang/probe include/xinchuang/repair \
        include/xinchuang/player include/xinchuang/app include/xinchuang/ui \
        src/core src/probe src/repair src/player src/ui tests docs/product docs/qa; do
        if [[ -d "${XC_ROOT}/${directory}" ]]; then
            find "${XC_ROOT}/${directory}" -type f -print0 2>/dev/null >> "${target_file}"
        fi
    done
    while IFS= read -r -d '' found_file; do
        printf '%s\n' "${found_file#"${XC_ROOT}/"}" >> "${target_file}.names"
    done < "${target_file}"
    : > "${target_file}"
    for file in \
        src/app/PlaybackController.cpp tools/run_core_tests.sh \
        cmake/Toolchain-arm64.cmake cmake/Toolchain-loongarch.cmake; do
        [[ -f "${XC_ROOT}/${file}" ]] && printf '%s\n' "${file}" >> "${target_file}.names"
    done
    for file in "${XC_ROOT}"/docs/architecture/ADR-00[1-4]*; do
        [[ -f "${file}" ]] && printf '%s\n' "docs/architecture/$(basename "${file}")" >> "${target_file}.names"
    done

    LC_ALL=C sort -u "${target_file}.names" > "${sorted_file}"
    : > "${primary}"
    while IFS= read -r file; do
        _xc_baseline_exempt "${file}" && continue
        (cd "${XC_ROOT}" && sha256sum "${file}") >> "${primary}"
    done < "${sorted_file}"
    : > "${mirror}"
    cat "${primary}" >> "${mirror}"
    log "黑名单基线已生成：${primary#"${XC_ROOT}/"}（镜像 ${mirror#"${XC_ROOT}/"}）"
}

verify_baseline() {
    local baseline="" candidate output rc
    for candidate in "${XC_ROOT}/build/kylin/baseline.sha256" "${XC_ROOT}/.local-deps/baseline.sha256"; do
        if [[ -f "${candidate}" ]]; then
            baseline="${candidate}"
            break
        fi
    done
    [[ -n "${baseline}" ]] || { fail "未找到黑名单基线（build/kylin 或 .local-deps）"; return 1; }
    output="$(cd "${XC_ROOT}" && LC_ALL=C sha256sum -c "${baseline}" 2>&1)" && rc=0 || rc=$?
    if [[ "${rc}" -ne 0 ]]; then
        printf '%s\n' "${output}" | grep -v ': OK$' >&2 || true
        fail "黑名单文件与基线不一致，需复核业务源码零改动边界"
        return 1
    fi
    log "黑名单 sha256 比对通过：$(wc -l < "${baseline}") 个文件未改动"
}

# ===== check_no_system_writes：静态扫描系统级写入/提权模式（设计 §2.2） =====
check_no_system_writes() {
    local -a scripts=() patterns=() script pattern hit
    for script in "${XC_ROOT}"/tools/kylin-*.sh; do
        [[ -f "${script}" ]] && scripts+=("${script}")
    done
    # 模式分段拼接，避免本函数自身将禁词写入脚本正文。
    patterns=(
        "su""do"
        "apt""[[:space:]]*""install"
        "apt-get""[[:space:]]*""install"
        "dpkg""[[:space:]]*""-i"
        "make""[[:space:]]*""install"
        "cmake""[[:space:]]*""--install"
    )
    local rc=0
    for script in "${scripts[@]}"; do
        for pattern in "${patterns[@]}"; do
            if hit="$(grep -nEv '^[[:space:]]*#' "${script}" | grep -En "${pattern}" | head -1)"; then
                log "系统写入静态检查命中：${script#"${XC_ROOT}/"}:${hit}"
                rc=1
            fi
        done
    done
    if [[ "${rc}" -eq 0 ]]; then
        log "系统写入静态检查通过：${#scripts[@]} 个脚本无提权/系统级安装模式"
    fi
    return "${rc}"
}
