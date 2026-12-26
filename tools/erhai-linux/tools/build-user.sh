#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause-Patent
set -eu
unset SDKROOT
src=$(cd "$(dirname "$0")/.." && pwd)
xcrun --sdk macosx clang -std=c11 -Wall -Wextra -Werror -arch arm64 -mmacosx-version-min=14.0 -O2 \
   "$src/user/erhai-virt.c" -framework CoreFoundation -framework IOKit -o "${1:-erhai-virt}"
