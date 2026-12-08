#!/usr/bin/env bash
# 银河麒麟 V10 SP1 兼容构建：从 Ubuntu 18.04(bionic, glibc 2.27) 拉取工具链与运行库。
# 全程非 root：apt-get download + dpkg-deb -x 解包到 .local-deps/compat227/root。
set -euo pipefail

XC_SCRIPT_NAME="compat227-bootstrap"
XC_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BASE="${XC_ROOT}/.local-deps/compat227"
ROOT_DIR="${BASE}/root"
LIST="${BASE}/apt/etc/bionic.list"
STATUS="${BASE}/apt/etc/empty-status"
APT_LISTS="${BASE}/apt/lists"
APT_CACHE="${BASE}/apt"
ARCHIVES="${APT_CACHE}/archives"

mkdir -p "${BASE}/apt/etc" "${APT_LISTS}" "${ARCHIVES}/partial" "${ROOT_DIR}"

printf 'deb http://archive.ubuntu.com/ubuntu bionic main universe\n' > "${LIST}"
: > "${STATUS}"

AOPTS=(
    -o "Dir::Etc::sourcelist=${LIST}"
    -o 'Dir::Etc::sourceparts=-'
    -o "Dir::State::lists=${APT_LISTS}"
    -o "Dir::State::status=${STATUS}"
    -o "Dir::Cache=${APT_CACHE}"
    -o APT::Get::List-Cleanup=0
    -o APT::Get::AllowUnauthenticated=true
    -o Acquire::AllowInsecureRepositories=true
    -o Acquire::AllowDowngradeToInsecureRepositories=true
)

printf '[compat227] %s\n' "${*}"

case "${1:-all}" in
    update)
        apt-get "${AOPTS[@]}" update
        ;;
    simulate)
        # 只做依赖求解，不落盘
        apt-get "${AOPTS[@]}" -s install --no-install-recommends \
            g++-7 gcc-7 libc6-dev libstdc++-7-dev linux-libc-dev \
            qtbase5-dev libqt5widgets5 libqt5gui5 libqt5core5a \
            libqt5network5 libqt5dbus5 libqt5xml5 libqt5sql5 \
            libqt5printsupport5 libqt5concurrent5 libqt5test5 \
            libmpv-dev libmpv1 ffmpeg 2>&1 | tail -40
        ;;
    download)
        apt-get "${AOPTS[@]}" install --download-only --no-install-recommends -y \
            g++-7 gcc-7 libc6-dev libstdc++-7-dev linux-libc-dev \
            qtbase5-dev libqt5widgets5 libqt5gui5 libqt5core5a \
            libqt5network5 libqt5dbus5 libqt5xml5 libqt5sql5 \
            libqt5printsupport5 libqt5concurrent5 libqt5test5 \
            libmpv-dev libmpv1 ffmpeg
        ;;
    extract)
        count=0
        for deb in "${ARCHIVES}"/*.deb; do
            [[ -f "${deb}" ]] || continue
            # 与 kylin-common.sh unpack_all 一致：不恢复属主/模式，避免无提权环境被拦截。
            dpkg-deb --fsys-tarfile "${deb}" | tar -x -m --no-same-owner \
                --no-same-permissions -C "${ROOT_DIR}" || {
                printf '[compat227] 解包失败：%s\n' "$(basename "${deb}")" >&2
                exit 1
            }
            count=$((count + 1))
        done
        printf '[compat227] 解包 %s 个 deb 到 %s\n' "${count}" "${ROOT_DIR#"${XC_ROOT}/"}"
        # 修正 pkg-config 前缀，使 mpv/Qt 的 .pc 指向解包前缀
        # 本环境 /dev/fd 进程替换可能失效：先落临时文件再遍历。
        pc_list="${BASE}/.tmp-pc-list"
        find "${ROOT_DIR}" -type f -name '*.pc' > "${pc_list}"
        while IFS= read -r pc; do
            [[ -z "${pc}" ]] && continue
            sed -i \
                -e "s|^prefix=/usr[[:space:]]*$|prefix=${ROOT_DIR}/usr|" \
                -e "s|^prefix=/usr/[[:space:]]*$|prefix=${ROOT_DIR}/usr/|" \
                -e "s|^libdir=/usr/lib|libdir=${ROOT_DIR}/usr/lib|" \
                -e "s|^includedir=/usr/include|includedir=${ROOT_DIR}/usr/include|" \
                "${pc}" 2>/dev/null || true
        done < "${pc_list}"
        printf '[compat227] pkg-config .pc 前缀已重写\n'
        ;;
    fixlinks)
        # 绝对符号链接重定向到解包前缀，避免解析到 V11 宿主库（glibc 2.38）。
        link_list="${BASE}/.tmp-link-list"
        find "${ROOT_DIR}" -type l -print0 > "${link_list}"
        count=0
        while IFS= read -r -d '' link; do
            target="$(readlink "${link}" 2>/dev/null || true)"
            [[ "${target}" == /* ]] || continue
            [[ "${target}" == "${ROOT_DIR}/"* ]] && continue
            rewritten="${ROOT_DIR}${target}"
            if [[ -e "${rewritten}" || -L "${rewritten}" ]]; then
                ln -sfn "${rewritten}" "${link}" 2>/dev/null && count=$((count + 1))
            fi
        done < "${link_list}"
        printf '[compat227] 绝对符号链接重定向 %s 个\n' "${count}"
        ;;
    compiler-libs)
        # 只暴露 bionic 工具链真正缺失的库给 LD_LIBRARY_PATH，
        # 绝不把 bionic libc/libstdc++ 注入系统工具的地址空间。
        mkdir -p "${BASE}/compiler-libs"
        for name in libisl.so.19 libbfd-2.30-system.so; do
            source_lib="${ROOT_DIR}/usr/lib/x86_64-linux-gnu/${name}"
            [[ -e "${source_lib}" ]] || continue
            ln -sfn "../root/usr/lib/x86_64-linux-gnu/${name}" "${BASE}/compiler-libs/${name}" || true
        done
        # g++/gcc 通用名（bionic meta 包未纳入下载清单）
        ln -sfn x86_64-linux-gnu-g++-7 "${ROOT_DIR}/usr/bin/g++" || true
        ln -sfn x86_64-linux-gnu-gcc-7 "${ROOT_DIR}/usr/bin/gcc" || true
        ln -sfn x86_64-linux-gnu-g++-7 "${ROOT_DIR}/usr/bin/c++" || true
        ln -sfn x86_64-linux-gnu-gcc-7 "${ROOT_DIR}/usr/bin/cc" || true
        printf '[compat227] 编译器隔离库与通用名准备完成\n'
        ;;
    qtpatch)
        bash "${XC_ROOT}/tools/compat227-patch-qt.sh"
        ;;
    all)
        "${BASH_SOURCE[0]}" update
        "${BASH_SOURCE[0]}" download
        "${BASH_SOURCE[0]}" extract
        "${BASH_SOURCE[0]}" fixlinks
        "${BASH_SOURCE[0]}" compiler-libs
        "${BASH_SOURCE[0]}" qtpatch
        ;;
    *)
        echo "用法: $0 {update|simulate|download|extract|all}" >&2
        exit 2
        ;;
esac
