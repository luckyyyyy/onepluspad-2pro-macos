#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause-Patent
set -eu
unset SDKROOT
base=$(cd "$(dirname "$0")/.." && pwd)
deps=${DEPS:-$PWD}
xcrun --sdk macosx clang -std=c11 -O3 -arch arm64 -mmacosx-version-min=27.2 -Wall -Wextra -Werror \
    -I"$deps/slirp/src" -I"$deps/netbuild" "$base/user/vmm.c" "$deps/netbuild/libslirp.a" \
    /opt/homebrew/opt/glib/lib/libglib-2.0.a /opt/homebrew/opt/gettext/lib/libintl.a \
    /opt/homebrew/opt/pcre2/lib/libpcre2-8.a -liconv -lresolv -Wl,-dead_strip \
    -framework IOKit -framework Foundation -framework CoreFoundation -framework AppKit -framework Carbon -o "${1:-vmm}"
