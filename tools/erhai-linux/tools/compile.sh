#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause-Patent
set -eu
unset SDKROOT
base=$(cd "$(dirname "$0")/.." && pwd)
sdk=$(xcrun --sdk macosx --show-sdk-path)
xcrun clang++ -target arm64e-apple-macos14 -mkernel -fapple-kext -fno-exceptions -fno-rtti -std=c++17 -ffreestanding -mgeneral-regs-only -O2 -nostdinc -isystem "$sdk/System/Library/Frameworks/Kernel.framework/Headers" -isystem "$(xcrun clang -print-resource-dir)/include" -DKERNEL -c "$base/kernel/ErhaiGunyah.cpp" -o "${1:?give output path}"
