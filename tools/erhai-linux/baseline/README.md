<!-- SPDX-License-Identifier: BSD-2-Clause-Patent -->
# 同机参考组

实测使用项目 v0.17.0 临时 Linux 安装环境，只用内存盘和 USB 串口。宿主内核 7.4.0-rc2-erhai-dev-ge87020348141-af979cf31。用户空间是 Ubuntu 26.04 arm64 精简 chroot，参考 VMM 来自 GunyahVM 1.8.0-1 的 crosvm。没有运行 Ubuntu 桌面、图形前端或完整系统服务。/sys/devices/system/cpu/cpufreq 未列出策略，无法证明 CPU 频率与日用 Ubuntu 一致。不得把本组当作完整 Ubuntu 对照。两组使用 4 个 vCPU、2048 MiB、4 MiB restricted DMA、同一 Linux 6.1.195 内核和只读 ext4 盘。crosvm 从 RAM 内划出 DMA，XNU 另外分配，实际 MemTotal 会有差别。两组均为热缓存测试，crosvm 使用 tmpfs 上的镜像和 io_uring，XNU 使用只读文件映射。

1. 在 Apple Silicon 上完成 Linux 构建，用 `bash baseline/prepare.sh payload` 生成 Ubuntu 精简环境。向 USB 主机复制结果、benchmark.cmd、net.cmd、该目录脚本、上游 tools/installer/transport.py 与版本匹配的八个 Gunyah 模块。Image.test 是同时支持 PCI 和 MMIO 的内核，复制为 Image。用 SHA-256 验证来源。临时系统中未启用 crosvm 的进程沙箱，限离线可信镜像和这台测试机。
2. 使用对应设备的 fastboot 临时启动项目安装镜像，只连接串口，不运行安装器或写分区。将核对过的 USB 序列号放在私有工作目录 board.serial。运行 `python3 usb.py setup`，确认 /dev/gunyah、根盘摘要与 Ubuntu 版本，再执行 `python3 usb.py send start.sh` 和 `python3 usb.py cmd 'sh /tmp/ev-u/start.sh'`。
3. 结束后通过 `python3 usb.py cmd 'cd /tmp/ev-u; cat hvc.log; tail -2 uart.log; tail -3 /tmp/v.log'` 保存结果。网络单独用 network.sh、startnet.sh 和 net.cmd，宿主侧用 BusyBox httpd 绑定临时 TAP 的 192.0.2.1:8000，提供 4 MiB 零数据。计时精度有限，跨后端比较只用 ICMP 回包。回到 bootloader 用 `python3 usb.py back`，再临时启动 XNU。
