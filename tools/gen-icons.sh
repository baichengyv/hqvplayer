#!/usr/bin/env bash
# 桌面图标再生成：从品牌主图 resources/brand/hqvplayer-logo.png（用户提供的 Q 标，
# 抠图后透明底）用 ImageMagick 缩放出 8 个尺寸 PNG，并同步生成内嵌 PNG 的 SVG 包装。
#
# 0.6.2 起品牌图标不再是程序化矢量：LogoArt 仅作运行期读不到资源时的兜底，
# 因此这里不再构建/调用 hqvplayer-icon-gen 目标。
#
# 为什么仍要脚本：本机没有 rsvg-convert / inkscape / cairosvg，交付 Qt 5.9.5 也没有
# QtSvg 模块，SVG 无法在构建期或运行期被光栅化。PNG 序列在开发机生成一次并提交进仓库，
# 构建期完全不需要它（避免给 kylin-build.sh / compat227-build.sh 增加依赖）。
#
# 用法：bash tools/gen-icons.sh
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SRC="${ROOT}/resources/brand/hqvplayer-logo.png"
OUT_DIR="${ROOT}/resources/icons/app"
SVG_OUT="${ROOT}/resources/brand/hqvplayer.svg"
SIZES=(16 24 32 48 64 128 256 512)

[[ -f "${SRC}" ]] || { echo "[icons] 缺少品牌主图 ${SRC}" >&2; exit 1; }
command -v convert >/dev/null 2>&1 || { echo "[icons] 需要 ImageMagick convert" >&2; exit 1; }

mkdir -p "${OUT_DIR}"
for size in "${SIZES[@]}"; do
    convert "${SRC}" -filter Lanczos -resize "${size}x${size}" -strip \
        "${OUT_DIR}/hqvplayer-${size}.png"
done

# SVG 包装：内嵌 256px PNG，保证只读 SVG 的宿主也显示同一枚图标（已用 librsvg 验证可渲染）。
{
    printf '%s\n' '<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="256" height="256" viewBox="0 0 256 256">'
    printf '%s\n' '<!-- 由 tools/gen-icons.sh 生成：内嵌 256px PNG 的包装，勿手改。 -->'
    printf '%s' '<image x="0" y="0" width="256" height="256" xlink:href="data:image/png;base64,'
    base64 -w0 "${OUT_DIR}/hqvplayer-256.png"
    printf '%s\n' '"/>'
    printf '%s\n' '</svg>'
} > "${SVG_OUT}"

echo "[icons] PNG 序列："
ls -l "${OUT_DIR}"/hqvplayer-*.png
echo "[icons] SVG 包装：${SVG_OUT}"
