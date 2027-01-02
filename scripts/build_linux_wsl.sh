#!/usr/bin/env bash
set -euo pipefail

# Builds the Linux x64 ZealPlayer template inside WSL2 or native Linux and installs it
# into Templates/linux-x64/ so ZealEditor on Windows can export Linux Steam builds.
REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${REPO_ROOT}/build/linux-x64"
TEMPLATE_DIR="${REPO_ROOT}/Templates/linux-x64"

echo "[Zeal] Configuring Linux x64 Release build..."
cmake -S "${REPO_ROOT}" -B "${BUILD_DIR}" -DCMAKE_BUILD_TYPE=Release

echo "[Zeal] Building EngineRuntimeZeal, ZealEditor, ZealPlayer, and ZealTests..."
cmake --build "${BUILD_DIR}" --target EngineRuntimeZeal ZealEditor ZealPlayer ZealTests -j"$(nproc)"

echo "[Zeal] Running ZealTests on Linux..."
ctest --test-dir "${BUILD_DIR}" --output-on-failure

echo "[Zeal] Verifying \$ORIGIN RPATH for Steam Linux Runtime and ZealEditor..."
readelf -d "${BUILD_DIR}/bin/ZealPlayer" | grep -E "RUNPATH|RPATH" | grep '\$ORIGIN'
readelf -d "${BUILD_DIR}/bin/ZealEditor" | grep -E "RUNPATH|RPATH" | grep '\$ORIGIN'

echo "[Zeal] Installing template into ${TEMPLATE_DIR}..."
mkdir -p "${TEMPLATE_DIR}"
cp "${BUILD_DIR}/bin/ZealPlayer" "${TEMPLATE_DIR}/ZealPlayer"
cp "${BUILD_DIR}/bin/libEngineRuntimeZeal.so" "${TEMPLATE_DIR}/libEngineRuntimeZeal.so"
cp "${BUILD_DIR}/bin/NVIDIA-Blast-LICENSE.txt" "${TEMPLATE_DIR}/NVIDIA-Blast-LICENSE.txt"
chmod +x "${TEMPLATE_DIR}/ZealPlayer"

echo "[Zeal] Linux x64 template ready! ZealEditor will now show Linux (x64) as [Ready]."
