<!-- SPDX-License-Identifier: BSD-2-Clause-Patent -->
# Linux on Gunyah from XNU

Experimental fork-only proof of concept for [upstream task 500](https://github.com/yzddmr6/onepluspad-2pro-macos/issues/500).
The release build and installer do not include this code. The standalone build
uses v0.17.0 inputs. For a dedicated test tablet only. A development build
reset the host with a highly fragmented memory parcel. On uncertain ownership
the service quarantines the allocation until reboot. Only trusted administrators
and trusted guests should use this prototype.

* [Design and ownership](DESIGN.md)
* [Building and testing](BUILD.md)
* [Reference setup and limitations](baseline/README.md)

Run `ERHAI_REPO=../.. bash tests/run.sh` here on an Apple Silicon development
Mac. The offline counters are synthetic. Actual tablet captures stay local.
The scripts do not include firmware, Apple files or boot images.

## Current evidence

On SM8750, XNU started Linux 6.1.195 with four vCPUs, 2048 MiB, a read-only
ext4 virtio disk, hvc0 shell and virtio networking. Each of three 20-cycle
batches completed. Immediately after release, free plus inactive memory was
within 16 MiB of the preallocation value in 19, 16 and 11 cycles respectively.
The stability criterion remains open. Ten forced process exits were followed
by successful recreation. A separate debug build refused ten sleep requests
with a visible power assertion. Actual guest suspend was not tested.

| Five runs, median [range] | XNU | GunyahVM runtime on temporary Linux |
|---|---:|---:|
| sysbench CPU events/s | 14076.71 [14025.31–14821.29] | 6461.31 [6439.18–6477.24] |
| fio 4 KiB random read IOPS | 26800 [24000–31000] | 12700 [11300–19100] |
| fio 1 MiB sequential read MiB/s | 3026 [2640–4274] | 1723 [1331–2775] |

Both sides used the same Image and root filesystem. The reference was a
minimal Ubuntu userspace with no exposed frequency policy. Different host
caches, schedulers and DMA layouts limit comparisons. Mean gateway RTT for
five packets was 0.415 ms for userspace NAT and 0.164 ms for TAP. Full Ubuntu,
idle power, maintainer regression and design acceptance are outstanding.

The initial static BusyBox wget crashed with -T before opening a socket.
The revised guest uses dash and GNU Wget. Five 4 MiB reads with -T passed
the content check on the tablet. The performance table above predates that
root filesystem change. One allocation was refused by the fragmentation
guard before the network re-test. No VMID remained outstanding.

## Follow-up on the updated root disk

A five-run XNU retest with GNU Wget installed gave the following results.
There is no matched full Ubuntu reference for this disk.

| Metric | Median | Range |
|---|---:|---:|
| sysbench CPU events/s | 14162.90 | 14059.17–14965.53 |
| fio 4 KiB read IOPS | 25300 | 22300–26300 |
| fio 1 MiB read MiB/s | 4108 | 3909–4198 |

The debug image recorded ten visible sleep refusals with advancing heartbeats
and two timer wakes after the guest exited. One-minute display-off samples
on external power gave a median SystemLoad of 2754 mW on stock and 2301.5 mW
on the normal prototype. Different boot ages, temperatures and background
work prevent an equivalence or power-saving claim.

Use mode 6 only for Linux. Legacy diagnostic modes 3–5 do not check the
descriptor completion result. Mode 6 quarantines a failed completion.
The VMM requests DMA unmapping without verifying its return value. The
cleanup byte count alone cannot prove revocation of all existing mappings.

On the final mode 6 image ten forced closes recovered successfully and
three 20-cycle batches reached a shell and shut down 60/60 times. The
immediate free plus inactive deltas were within 16 MiB in 15, 19 and 16
cycles per batch. The first batch ran before boot health confirmation.
All 81 opens including the benchmark and forced closes matched cleanups.
The host memory criterion still fails.
