#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause-Patent
set -eu
unset SDKROOT
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
xcrun clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined -Ikernel tests/rm.cpp -o "$out/rm"
"$out/rm"
xcrun clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined -Ikernel tests/guest.cpp -o "$out/guest"
"$out/guest"
if [[ -n "${ERHAI_REPO:-}" ]]; then
    fixtures="$ERHAI_REPO/tests/linux_uefi/fixtures"
    xcrun clang -O2 -fsanitize=address,undefined -I"$ERHAI_REPO/boot/darwin" tests/fdt.c -o "$out/fdt"
    "$out/fdt" "$fixtures/android-live-sanitized.dtb" "$fixtures/sm8750-erhai.dtb"
fi
python3 tests/fixtures.py "$out"
for mode in 2 3 4 5; do
    python3 tools/validate.py --mode "$mode" "$out/phase$mode.json"
done
if python3 tools/validate.py --mode 5 "$out/phase5-timeout.json" >/dev/null 2>&1; then
    echo 'Unexpected success on incomplete VM_START' >&2
    exit 1
fi
echo 'PASS: rejected incomplete VM_START capture'
xcrun clang -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined tests/virtio.c -o "$out/virtio"
"$out/virtio"
xcrun clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined -Ikernel tests/select.cpp -o "$out/select"
"$out/select"
