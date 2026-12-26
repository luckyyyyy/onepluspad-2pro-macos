#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause-Patent
# Run in an empty working directory. Does not boot or write a tablet.
set -eu
umask 077
tools=$(cd "$(dirname "$0")" && pwd)
base=https://github.com/yzddmr6/onepluspad-2pro-macos
git clone --depth=1 --branch v0.17.0 "$base.git" repo
test "$(git -C repo rev-parse HEAD)" = 8ba1bacd308cd8c9f370867ffa0f331450a854c4
mkdir kc
for part in boot kernel; do
    file=erhai-prebuilt-$part.tar.zst
    curl --fail --location --retry 2 "$base/releases/download/v0.17.0/$file" -o "$file"
    case "$part" in
       boot) digest=1265df618f99d4e9f2cdf7b973bbc1cb925aa4e796786624a86b61b976657f6f;;
       kernel) digest=7c1f16175f6629d15e5b59303ecf31bc2a8bd8f5804b9756e2763a93937149a0;;
    esac
    echo "$digest  $file" | shasum -a 256 -c -
    tar xf "$file" -C kc
done
python3 -m venv venv
venv/bin/python -m pip install lzfse
venv/bin/python "$tools/apple.py"
python3 "$tools/shim.py"
