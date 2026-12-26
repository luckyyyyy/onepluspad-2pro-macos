#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause-Patent
# Run immediately after kernel.sh, in the same arm64 Linux source tree.
set -eu
export ARCH=arm64
scripts/config -e PCI -e PCI_MSI -e PCI_HOST_GENERIC -e VIRTIO_PCI -e VIRTIO_PCI_LEGACY \
    -e SERIAL_AMBA_PL011 -e SERIAL_AMBA_PL011_CONSOLE -e RSEQ -e SECCOMP -e PRINTK -e PRINTK_TIME -e KALLSYMS
make olddefconfig
cat .config >/out/pci.config
make -j14 Image
cat arch/arm64/boot/Image > /out/Image.test
cmp arch/arm64/boot/Image /out/Image.test
