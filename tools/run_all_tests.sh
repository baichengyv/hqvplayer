#!/usr/bin/env bash
# 目标环境完整测试脚本：纯逻辑直编测试 + CMake/CTest + 真实样本回归入口。
# 本机无 CMake/Qt/FFmpeg 时，仅执行纯逻辑部分并给出跳过说明。
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

echo "[run_all_tests] 第一步：纯逻辑单测（g++ 直编）"
bash "${ROOT_DIR}/tools/run_core_tests.sh"

echo "[run_all_tests] 第二步：目标环境构建与 CTest"
if command -v cmake >/dev/null 2>&1; then
    BUILD_DIR="${ROOT_DIR}/build/full"
    cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" -DXC_BUILD_TESTS=ON
    cmake --build "${BUILD_DIR}" --parallel
    ctest --test-dir "${BUILD_DIR}" --output-on-failure
else
    echo "[run_all_tests] 未找到 cmake，跳过目标环境构建与 CTest"
fi

echo "[run_all_tests] 第三步：真实样本回归入口"
SAMPLE_DIR="${XC_SAMPLE_DIR:-${ROOT_DIR}/tests/samples}"
if [ -d "${SAMPLE_DIR}" ]; then
    echo "[run_all_tests] 样本目录：${SAMPLE_DIR}（回归用例由交付流程补充）"
else
    echo "[run_all_tests] 未提供真实样本目录，跳过样本回归"
fi

echo "[run_all_tests] 完成"
