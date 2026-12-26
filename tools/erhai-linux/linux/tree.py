# SPDX-License-Identifier: BSD-2-Clause-Patent
import argparse
import subprocess
from pathlib import Path

p = argparse.ArgumentParser()
p.add_argument("memory", type=int)
p.add_argument("cpus", type=int)
p.add_argument("pool", type=int)
p.add_argument("name")
p.add_argument("--root", action="store_true")
p.add_argument("--extra", default="")
o = p.parse_args()
assert (
    64 <= o.memory <= 2048
    and o.memory % 2 == 0
    and 1 <= o.cpus <= 4
    and o.pool in (0, 2, 4, 8)
)
mem = o.memory << 20
pool = o.pool << 20
base = 0x80000000
rd = base + (32 << 20)
size = Path("ramfs.gz").stat().st_size
cmd = "earlycon=uart8250,mmio32,0x09000000 console=ttyS0,115200n8 loglevel=7 panic=-1 nokaslr"
if o.root:
    cmd += " root=/dev/vda rootfstype=ext4 ro rootwait console=hvc0 init=/init"
else:
    cmd += " rdinit=/init"
cmd += " " + o.extra
initrd = (
    ""
    if o.root
    else f"linux,initrd-start=<0 {rd:#x}>; linux,initrd-end=<0 {rd + size:#x}>;"
)
cpu = "".join(
    f'cpu@{i} {{ device_type="cpu"; compatible="arm,armv8"; reg=<{i}>; enable-method="psci"; }};\n'
    for i in range(o.cpus)
)
devices = reserved = bell = ""
if pool:
    for off in range(3):
        addr = 0xA000000 + off * 0x1000
        devices += f'virtio_mmio@{addr:x} {{ compatible="virtio,mmio"; reg=<0 {addr:#x} 0 0x1000>; interrupts=<0 16 1>; memory-region=<&bounce>; dma-coherent; }};\n'
    reserved = f'bounce: shm@{base + mem:x} {{ compatible="restricted-dma-pool"; qcom,label=<0x53484d31>; reg=<{(base + mem) >> 32} {(base + mem) & 0xFFFFFFFF:#x} 0 {pool:#x}>; }};'
    bell = """vdevices { generate="/hypervisor";
        bell-10 { vdevice-type="doorbell"; generate="/hypervisor/bell-10"; label=<10>;
        peer-default; source-can-clear; interrupts=<0 16 1>; }; };"""
tree = f'''/dts-v1/;
/ {{
    #address-cells=<2>; #size-cells=<2>; compatible="linux,dummy-virt"; interrupt-parent=<&gic>;
    memory {{ device_type="memory"; reg=<0 0x80000000 0 {mem:#x}>; }};
    chosen {{ bootargs="{cmd}"; stdout-path="/serial@9000000"; {initrd} }};
    gic: interrupt-controller {{ compatible="arm,gic-v3"; interrupt-controller; #interrupt-cells=<3>; #address-cells=<0>; }};
    cpus {{ #address-cells=<1>; #size-cells=<0>; {cpu} }};
    timer {{ compatible="arm,armv8-timer"; interrupts=<1 13 0xf04>, <1 14 0xf04>, <1 11 0xf04>, <1 10 0xf04>; always-on; }};
    psci {{ compatible="arm,psci-1.0"; method="hvc"; }};
    serial@9000000 {{ compatible="ns16550a"; reg=<0 0x09000000 0 0x100>; reg-shift=<2>; reg-io-width=<4>; clock-frequency=<1843200>; status="okay"; }};
    {devices}
    gunyah-vm-config {{
        image-name="erhai-linux"; vm-type="aarch64-guest"; os-type="linux"; kernel-entry-offset=<0 0>;
        memory {{ #address-cells=<2>; #size-cells=<2>; base-address=<0 0x80000000>; size-min=<0 {mem:#x}>; size-max=<0 {mem:#x}>; }};
        interrupts {{ config=<1>; }};
        vcpus {{ affinity="proxy"; config="/cpus"; sched-timeslice=<5000>; sched-priority=<0xffffffff>; }};
        {bell}
    }};
    reserved-memory {{ #address-cells=<2>; #size-cells=<2>; ranges; {reserved} }};
}};
'''
Path(o.name + ".dts").write_text(tree)
subprocess.run(
    ["dtc", "-q", "-I", "dts", "-O", "dtb", "-o", o.name + ".dtb", "-"],
    input=tree.encode(),
    check=True,
)
