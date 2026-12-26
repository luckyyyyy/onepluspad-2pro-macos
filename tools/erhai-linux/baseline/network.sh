#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause-Patent
cd /
export LD_LIBRARY_PATH=/usr/lib/gunyahvm/crosvm:/usr/lib/gunyahvm/renderer
exec /usr/lib/gunyahvm/crosvm/crosvm --no-syslog --log-level info run \
  --disable-sandbox --hypervisor gunyah --protected-vm-without-firmware --name erhai-test \
  --cpus 4 --mem 2048 --hugepages --no-pmu --no-smt --no-usb --swiotlb 4 \
  --net host-ip=192.0.2.1,netmask=255.255.255.0,mac=02:45:52:48:41:02 --block /root.img,ro=true,async-executor=uring,multiple-workers=true \
  --serial type=file,hardware=serial,num=1,path=/uart.log,console,earlycon \
  --serial type=file,hardware=virtio-console,num=1,path=/hvc.log,input=/cmd.in \
  --params 'root=/dev/vda rootfstype=ext4 ro rootwait console=hvc0 init=/init random.trust_cpu=on panic=-1 nokaslr' /Image
