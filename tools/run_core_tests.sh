#!/usr/bin/env bash
# 本机主验证入口：用 g++ 逐个编译 tests/test_*.cpp，链接 src/core/*.cpp 并运行。
# 任一测试编译失败或运行失败立即退出。
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
INCLUDE_DIR="${ROOT_DIR}/include"
CORE_SRC_DIR="${ROOT_DIR}/src/core"
TEST_DIR="${ROOT_DIR}/tests"
BUILD_DIR="${ROOT_DIR}/build/core-tests"

CXX_BIN="${CXX:-g++}"
CXX_FLAGS="-std=c++17 -Wall -Wextra -pthread -I${INCLUDE_DIR}"

mkdir -p "${BUILD_DIR}"

core_sources=()
for source in "${CORE_SRC_DIR}"/*.cpp; do
    [ -e "${source}" ] || continue
    core_sources+=("${source}")
done

# QA 集成测试需要应用编排层；src/app/main.cpp 是唯一 Qt 入口，不参与本机编译。
# src/app/MimeRegistrar.cpp 依赖 Qt5（QStandardPaths），同样由 GUI 可执行文件构建，
# 不进本脚本的纯 g++ 编译集合（与 CMakeLists.txt 中的排除规则保持一致）。
app_sources=()
for source in "${ROOT_DIR}"/src/app/*.cpp; do
    [ -e "${source}" ] || continue
    base_name="$(basename "${source}")"
    [ "${base_name}" = "main.cpp" ] && continue
    [ "${base_name}" = "MimeRegistrar.cpp" ] && continue
    app_sources+=("${source}")
done

# 应用编排层依赖 .dav 解封装探测模块（src/dav，纯 POSIX，无 Qt 依赖）。
dav_sources=()
for source in "${ROOT_DIR}"/src/dav/*.cpp; do
    [ -e "${source}" ] || continue
    dav_sources+=("${source}")
done

# 应用编排层还要用到随包 ffprobe 的音频流探测（src/video，纯 POSIX，无 Qt 依赖）。
video_sources=()
for source in "${ROOT_DIR}"/src/video/*.cpp; do
    [ -e "${source}" ] || continue
    video_sources+=("${source}")
done

passed=0
failed=0

for test_source in "${TEST_DIR}"/test_*.cpp; do
    [ -e "${test_source}" ] || continue
    name="$(basename "${test_source}" .cpp)"
    exe="${BUILD_DIR}/${name}"

    # 默认只链接 core；QA 编排层集成测试额外链接 app（桩为 header-only）。
    link_sources=("${core_sources[@]}")
    case "${name}" in
        test_qa_playback_controller)
            link_sources+=("${app_sources[@]}")
            link_sources+=("${dav_sources[@]}")
            link_sources+=("${video_sources[@]}")
            echo "[run_core_tests] ${name} 额外链接 src/app（排除 main.cpp）、src/dav 与 src/video"
            ;;
    esac

    echo "[run_core_tests] 编译 ${name} ..."
    if "${CXX_BIN}" ${CXX_FLAGS} "${test_source}" "${link_sources[@]}" -o "${exe}"; then
        echo "[run_core_tests] 运行 ${name} ..."
        if "${exe}"; then
            passed=$((passed + 1))
        else
            failed=$((failed + 1))
            echo "[run_core_tests] 运行失败：${name}" >&2
        fi
    else
        failed=$((failed + 1))
        echo "[run_core_tests] 编译失败：${name}" >&2
    fi
done

if [ "${passed}" -eq 0 ] && [ "${failed}" -eq 0 ]; then
    echo "[run_core_tests] 未发现测试文件，跳过"
fi

echo "[run_core_tests] 测试程序通过 ${passed} 个，失败 ${failed} 个"
if [ "${failed}" -ne 0 ]; then
    exit 1
fi
