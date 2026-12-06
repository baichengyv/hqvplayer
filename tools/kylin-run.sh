#!/usr/bin/env bash
# 银河麒麟 GUI 启动包装：隔离本地前缀环境后强制 xcb 平台插件，再 exec 播放器。
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "${ROOT_DIR}/tools/kylin-env.sh"

export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-xcb}"
DEFAULT_BINARY="${XC_ROOT:-${ROOT_DIR}}/build/kylin/bin/hqvplayer"
binary="${1:-${DEFAULT_BINARY}}"

if [[ ! -x "${binary}" ]]; then
    echo "[kylin:run] 可执行文件不存在：${binary}" >&2
    echo "[kylin:run] 请先执行 bash tools/kylin-build.sh，或传入可执行文件路径作为参数" >&2
    exit 1
fi

echo "[kylin:run] 启动 ${binary}（QT_QPA_PLATFORM=${QT_QPA_PLATFORM}）"
exec "${binary}" "${@:2}"
