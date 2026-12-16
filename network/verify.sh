#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

echo "=== [1/3] Debug build + CTest ==="
cmake -S "${SCRIPT_DIR}" -B /tmp/net_debug -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/net_debug -j
(cd /tmp/net_debug && ctest --output-on-failure)

echo "=== [2/3] Release build + CTest ==="
cmake -S "${SCRIPT_DIR}" -B /tmp/net_release -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/net_release -j
(cd /tmp/net_release && ctest --output-on-failure)

echo "=== [3/3] Address + UndefinedBehavior Sanitizers ==="
cmake -S "${SCRIPT_DIR}" -B /tmp/net_asan \
    -DCMAKE_BUILD_TYPE=Debug \
    -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
    -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build /tmp/net_asan -j
(cd /tmp/net_asan && ctest --output-on-failure)

echo "=== ALL NETWORK CHECKS PASSED ==="