#!/usr/bin/env bash
# 银河麒麟 .deb 打包：把 GUI 可执行文件、自带库、Qt 平台插件、启动脚本与桌面入口
# 组装成可安装的 amd64 包。无需 root；产物落在 build/package/。
set -euo pipefail

XC_SCRIPT_NAME="package"
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/kylin-common.sh"
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/kylin-env.sh"

GUI_BIN="${XC_BUILD_DIR}/bin/hqvplayer"
if [[ ! -x "${GUI_BIN}" ]]; then
    fail "GUI 可执行文件不存在：${GUI_BIN}，请先执行 tools/kylin-build.sh 并确认全量构建成功"
    exit 1
fi

PKG_NAME="hqvplayer"
PKG_VERSION="0.7.0"
PKG_ROOT="${XC_ROOT}/build/package/${PKG_NAME}_${PKG_VERSION}_amd64"
OUT_DIR="${XC_ROOT}/build/package"

# 打包根：每次使用全新子目录，避免对旧目录做删除操作（兼容受限安全策略）。
# 旧目录保留在 build/package/ 下，不影响产物； DATESTAMP 便于区分历次产物。
mkdir -p \
    "${PKG_ROOT}/DEBIAN" \
    "${PKG_ROOT}/opt/${PKG_NAME}/bin" \
    "${PKG_ROOT}/opt/${PKG_NAME}/lib/platforms" \
    "${PKG_ROOT}/usr/bin" \
    "${PKG_ROOT}/usr/share/applications" \
    "${PKG_ROOT}/usr/share/mime/packages" \
    "${PKG_ROOT}/usr/share/icons/hicolor/scalable/apps" \
    "${PKG_ROOT}/usr/share/icons/hicolor/16x16/apps" \
    "${PKG_ROOT}/usr/share/icons/hicolor/24x24/apps" \
    "${PKG_ROOT}/usr/share/icons/hicolor/32x32/apps" \
    "${PKG_ROOT}/usr/share/icons/hicolor/48x48/apps" \
    "${PKG_ROOT}/usr/share/icons/hicolor/64x64/apps" \
    "${PKG_ROOT}/usr/share/icons/hicolor/128x128/apps" \
    "${PKG_ROOT}/usr/share/icons/hicolor/256x256/apps" \
    "${PKG_ROOT}/usr/share/icons/hicolor/512x512/apps"

# ---- 主程序 ----
install -m 0755 "${GUI_BIN}" "${PKG_ROOT}/opt/${PKG_NAME}/bin/hqvplayer"

# ---- qt.conf：让 Qt 从自带 lib/ 定位平台插件 ----
cat > "${PKG_ROOT}/opt/${PKG_NAME}/bin/qt.conf" <<'EOF'
[Paths]
Plugins = ../lib
EOF

# ---- 启动包装脚本：设置隔离环境后 exec 真正二进制 ----
cat > "${PKG_ROOT}/usr/bin/hqvplayer" <<EOF
#!/bin/sh
# HQvPlayer 启动器：优先使用随包自带库与插件，强制 xcb 以适配 mpv wid 嵌入。
XC_ROOT=/opt/${PKG_NAME}
export LD_LIBRARY_PATH="\${XC_ROOT}/lib\${LD_LIBRARY_PATH:+\${LD_LIBRARY_PATH}}"
export QT_QPA_PLATFORM="\${QT_QPA_PLATFORM:-xcb}"
export QT_QPA_PLATFORM_PLUGIN_PATH="\${XC_ROOT}/lib/platforms"
export QT_PLUGIN_PATH="\${XC_ROOT}/lib"
# 探测/修复工具优先用随包自带版本；LD_LIBRARY_PATH 已指向包内 libav*，
# 因此这些工具会加载包内解码库，离网机无需另装 ffmpeg 包。
export XC_FFPROBE="\${XC_FFPROBE:-/opt/${PKG_NAME}/bin/ffprobe}"
export XC_FFMPEG="\${XC_FFMPEG:-/opt/${PKG_NAME}/bin/ffmpeg}"
# mpv 要求数值 locale 为 C（Qt 会在构造时重置 setlocale，故用环境变量在进程启动前固定）。
export LC_NUMERIC=C
export XC_CACHE_DIR="\${XC_CACHE_DIR:-\${XDG_CACHE_HOME:-\$HOME/.cache}/hqvplayer/proxy}"
exec "\${XC_ROOT}/bin/hqvplayer" "\$@"
EOF
chmod 0755 "${PKG_ROOT}/usr/bin/hqvplayer"

# ---- 自带共享库（Qt5 / libmpv / libav* 等，来自构建归集）----
# 说明：本环境 process substitution 的 /dev/fd 可能失效，统一先落临时文件再遍历。
lib_list="${XC_ROOT}/.local-deps/.tmp-package-libs"
find "${XC_BUILD_DIR}/lib" -maxdepth 1 \( -type f -o -type l \) 2>/dev/null \
    | grep -E '\.(so|so\.[0-9].*)$' > "${lib_list}" || true
lib_count=0
while IFS= read -r library; do
    [[ -z "${library}" ]] && continue
    if cp -L "${library}" "${PKG_ROOT}/opt/${PKG_NAME}/lib/" 2>/dev/null; then
        lib_count=$((lib_count + 1))
    else
        log "打包库复制失败（跳过）：${library}"
    fi
done < "${lib_list}"
log "自带共享库：${lib_count} 个"

# ---- 补齐 FFmpeg 解码链全部运行库（libav* / libsw*）----
# libmpv 内嵌解码器，但动态链接 libavcodec/libavformat/libavutil/
# libavfilter/libavdevice/libswscale/libswresample 七大库。构建树只归集了前三个，
# 其余从系统加载 —— 这是"离网机缺 ffmpeg 就放不了"的根因。这里从本地依赖前缀
# 把七个库（含全部版本文件）统一拷进包内，让解码链完全自包含。
av_list="${XC_ROOT}/.local-deps/.tmp-package-av-libs"
find "${XC_DEPS_USR}/${XC_ARCH_LIB}" "${XC_DEPS_USR}/lib" -maxdepth 1 \
    \( -type f -o -type l \) 2>/dev/null \
    | grep -E '/lib(avcodec|avformat|avutil|avfilter|avdevice|swscale|swresample)\.so' \
    > "${av_list}" || true
av_count=0
while IFS= read -r library; do
    [[ -z "${library}" ]] && continue
    cp -L "${library}" "${PKG_ROOT}/opt/${PKG_NAME}/lib/" 2>/dev/null && av_count=$((av_count + 1)) || true
done < "${av_list}"
log "补齐 FFmpeg 解码链库：${av_count} 个"

# ---- ffprobe / ffmpeg 可执行文件（轻量探测与后台修复子进程用）----
# 主程序解码靠上面的 libav* 已自包含；ffprobe/ffmpeg 仅用于探测元数据与畸形录像修复。
# 播放不依赖它们：探测失败会自动降级（按扩展名推断），修复失败按既有策略兜底。
# 随包带上以便目标机无需另装 ffmpeg 包；这些二进制的 150+ 可选编码库属于桌面 OS
# 基础层（与 libc 同级），由银河麒麟系统提供，不纳入本包。
tool_count=0
for tool in ffprobe ffmpeg; do
    tool_src="${XC_DEPS_USR}/bin/${tool}"
    [[ -x "${tool_src}" ]] || tool_src="/usr/bin/${tool}"
    if [[ -x "${tool_src}" ]]; then
        install -m 0755 "${tool_src}" "${PKG_ROOT}/opt/${PKG_NAME}/bin/${tool}"
        tool_count=$((tool_count + 1))
    else
        log "警告：未找到 ${tool} 可执行文件，探测/修复功能将降级"
    fi
done
log "随包 ffprobe/ffmpeg：${tool_count} 个"

# 若构建树未归集库，则从本地依赖前缀直接补齐。
if [[ "${lib_count}" -eq 0 ]]; then
    find "${XC_DEPS_USR}/${XC_ARCH_LIB}" "${XC_DEPS_USR}/lib" \( -type f -o -type l \) 2>/dev/null \
        | grep -E '/(libQt5[^/]*\.so|libmpv[^/]*\.so|libavcodec[^/]*\.so|libavformat[^/]*\.so|libavutil[^/]*\.so)' \
        > "${lib_list}" || true
    while IFS= read -r library; do
        [[ -z "${library}" ]] && continue
        cp -L "${library}" "${PKG_ROOT}/opt/${PKG_NAME}/lib/" 2>/dev/null || true
    done < "${lib_list}"
    log "从本地依赖前缀补齐库完成"
fi

# ---- Qt 平台插件（xcb 必须有，其它一并带上）----
plugin_count=0
plugin_list="${XC_ROOT}/.local-deps/.tmp-package-plugins"
: > "${plugin_list}"
for plugin_dir in \
    "${XC_BUILD_DIR}/lib/platforms" \
    "${XC_DEPS_USR}/${XC_ARCH_LIB}/qt5/plugins/platforms"; do
    if [[ -d "${plugin_dir}" ]]; then
        find "${plugin_dir}" -maxdepth 1 -type f -name '*.so' 2>/dev/null >> "${plugin_list}" || true
    fi
done
while IFS= read -r plugin; do
    [[ -z "${plugin}" ]] && continue
    cp -L "${plugin}" "${PKG_ROOT}/opt/${PKG_NAME}/lib/platforms/" 2>/dev/null && plugin_count=$((plugin_count + 1)) || true
done < "${plugin_list}"
if [[ ! -f "${PKG_ROOT}/opt/${PKG_NAME}/lib/platforms/libqxcb.so" ]]; then
    fail "缺少 Qt xcb 平台插件 libqxcb.so，GUI 将无法在当前会话启动"
    exit 1
fi
log "Qt 平台插件：${plugin_count} 个（含 libqxcb.so）"

# ---- 版本清单 ----
if [[ -f "${XC_BUILD_DIR}/VersionManifest.txt" ]]; then
    install -m 0644 "${XC_BUILD_DIR}/VersionManifest.txt" \
        "${PKG_ROOT}/opt/${PKG_NAME}/share/VersionManifest.txt" 2>/dev/null || {
        mkdir -p "${PKG_ROOT}/opt/${PKG_NAME}/share"
        install -m 0644 "${XC_BUILD_DIR}/VersionManifest.txt" \
            "${PKG_ROOT}/opt/${PKG_NAME}/share/VersionManifest.txt"
    }
fi

# ---- MIME 类型定义（video/x-dav）----
# 0.5.1 缺陷修复：银河麒麟系统未定义 video/x-dav，桌面入口里写 MimeType=video/x-dav
# 只是"空声明"，.dav 会落到 application/octet-stream，文件管理器因此不认。
# 随包提供类型定义并让 postinst 刷新系统 MIME 数据库；用户级兜底注册见
# src/app/MimeRegistrar.cpp（kare 容器里系统级写入需要 root，只能走用户级）。
cat > "${PKG_ROOT}/usr/share/mime/packages/${PKG_NAME}.xml" <<'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<mime-info xmlns="http://www.freedesktop.org/standards/shared-mime-info">
  <mime-type type="video/x-dav">
    <comment>Dahua surveillance video</comment>
    <comment xml:lang="zh_CN">大华监控录像</comment>
    <glob pattern="*.dav"/>
    <magic priority="60">
      <match value="DAHUA" type="string" offset="0"/>
    </magic>
    <magic priority="50">
      <match value="DHAV" type="string" offset="0"/>
    </magic>
  </mime-type>
</mime-info>
EOF

# ---- 桌面入口 ----
cat > "${PKG_ROOT}/usr/share/applications/${PKG_NAME}.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Version=1.0
Name=HQvPlayer
Comment=HQvPlayer 播放器 —— 本地视频 / 音乐播放（深色自绘界面）
Comment[en_US]=HQvPlayer — local video and music player (dark frameless UI)
Exec=hqvplayer %f
Icon=hqvplayer
Terminal=false
Categories=AudioVideo;Player;Video;
MimeType=video/mp4;video/x-matroska;video/x-msvideo;video/quicktime;video/mpeg;video/x-flv;video/webm;video/x-ms-wmv;audio/mpeg;audio/mp4;audio/flac;audio/x-flac;audio/x-wav;audio/wav;audio/aac;audio/ogg;audio/x-vorbis+ogg;audio/x-ms-wma;audio/x-ape;audio/midi;video/x-dav;video/dav;
EOF

# ---- 图标：内嵌 PNG 的 SVG 包装 + 8 个尺寸 PNG ----
# 0.6.2 起品牌图标是用户提供的 Q 标（抠图透明底），矢量真源已不存在；
# SVG 只是内嵌 256px PNG 的包装（部分宿主文件管理器只能读 SVG，故一并安装）；
# 程序内渲染与任务栏取图一律走 PNG（交付 Qt 5.9.5 无 QtSvg，PNG 编译进 QtGui）。
install -m 0644 "${XC_ROOT}/resources/brand/hqvplayer.svg" \
    "${PKG_ROOT}/usr/share/icons/hicolor/scalable/apps/${PKG_NAME}.svg"

icon_png_count=0
for icon_size in 16 24 32 48 64 128 256 512; do
    icon_src="${XC_ROOT}/resources/icons/app/${PKG_NAME}-${icon_size}.png"
    if [[ ! -f "${icon_src}" ]]; then
        fail "缺少桌面图标 ${icon_src}（先执行 bash tools/gen-icons.sh 生成并提交）"
        exit 1
    fi
    install -m 0644 "${icon_src}" \
        "${PKG_ROOT}/usr/share/icons/hicolor/${icon_size}x${icon_size}/apps/${PKG_NAME}.png"
    icon_png_count=$((icon_png_count + 1))
done
log "桌面图标：1 个 SVG + ${icon_png_count} 个 PNG"

# ---- DEBIAN/postinst：刷新桌面数据库，让 MIME 关联在「打开方式」中可见 ----
# 默认播放器本身由应用首次启动时的问答框引导设置（用户会话内 xdg-mime），
# 此处只做无副作用的桌面入口注册，不代替用户设默认。
cat > "${PKG_ROOT}/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
# 刷新 MIME 数据库：把 video/x-dav 类型真正注册进系统数据库，
# 否则桌面入口的 MimeType 声明依旧是空声明（.dav 仍会落到 octet-stream）。
if command -v update-mime-database >/dev/null 2>&1; then
    update-mime-database /usr/share/mime >/dev/null 2>&1 || true
fi
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database /usr/share/applications >/dev/null 2>&1 || true
fi
exit 0
EOF
chmod 0755 "${PKG_ROOT}/DEBIAN/postinst"

# ---- DEBIAN/control ----
cat > "${PKG_ROOT}/DEBIAN/control" <<EOF
Package: ${PKG_NAME}
Version: ${PKG_VERSION}
Section: utils
Priority: optional
Architecture: amd64
Maintainer: 信创平台团队 <support@example.com>
Depends: libc6, libstdc++6
Description: HQvPlayer 本地视频 / 音乐播放器
 自主可控的本地视频与音乐播放器，Qt5 Widgets + libmpv，支持本地开放格式、
 音频播放、LRC 歌词与视频抽帧，监控导出录像畸形自动后台修复。
 播放列表支持鼠标可达的删除入口（右键菜单 / 条目「×」/ 侧栏删除按钮），
 控制栏外侧一对键为快退/快进 10 秒、内侧一对键为上一个/下一个，
 逐帧步进收在「⋯」菜单内，控制栏按自身宽度分级降级，中央打开按钮居中于视频区。
 深色中性灰阶主题（无强调色），无边框圆角自绘窗口与程序化矢量图标体系。
 自带 video/x-dav MIME 类型定义与桌面入口（含 .dav 双击关联），
 自带 Qt5 / libmpv / FFmpeg 全套解码库与 ffprobe/ffmpeg 工具，
 离网安装无需另装 ffmpeg 包；RUNPATH 固定 \$ORIGIN/../lib。
EOF

# ---- 构建 .deb ----
DEB_FILE="${OUT_DIR}/${PKG_NAME}_${PKG_VERSION}_amd64.deb"
dpkg-deb --build --root-owner-group "${PKG_ROOT}" "${DEB_FILE}"
log "打包完成：${DEB_FILE#"${XC_ROOT}/"}"

echo ""
echo "===== 包信息 ====="
dpkg-deb --info "${DEB_FILE}" > "${XC_ROOT}/.local-deps/.tmp-package-info.txt" 2>&1 || true
head -20 "${XC_ROOT}/.local-deps/.tmp-package-info.txt"
echo ""
echo "===== 包内文件（前 20 项）====="
dpkg-deb --contents "${DEB_FILE}" > "${XC_ROOT}/.local-deps/.tmp-package-contents.txt" 2>&1 || true
head -20 "${XC_ROOT}/.local-deps/.tmp-package-contents.txt"
echo ""
echo "文件：${DEB_FILE}"
echo "大小：$(du -h "${DEB_FILE}" | cut -f1)"
