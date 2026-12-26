#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause-Patent
set -eu
git clone --depth=1 --branch v4.9.1 https://gitlab.freedesktop.org/slirp/libslirp.git slirp
test "$(git -C slirp rev-parse HEAD)" = 9c744e1e52aa0d9646ed91d789d588696292c21e
python3 -m venv netenv
netenv/bin/python -m pip install meson
export PATH="$PWD/netenv/bin:$PATH"
meson setup --default-library=static --buildtype=release netbuild slirp
ninja -C netbuild libslirp.a
