<!-- SPDX-License-Identifier: BSD-2-Clause-Patent -->
# SM8750 上的 XNU Gunyah Linux 原型

## 运行方式

主机保持在 EL1。使用出厂 Gunyah 执行 AArch64 来宾。启动时只由引导层把固件设备树里的 RM 队列描述复制到 XNU 可读的节点。第一阶段实测见 早期串口测量，得到 HYP_IDENTIFY 0x5100000000008001、VMID 3 和中断字段 960、961。该探测及后续的算术程序是先前版本的实验。完整 Linux 用模式 6，驱动无常驻轮询线程、无定期计时器、无预留来宾 RAM。未运行虚拟机时仍有内核映像和服务对象开销，空闲功耗需要另测。

[内核服务](kernel/ErhaiGunyah.cpp) 限管理员打开客户端。[控制接口](kernel/Control.hpp) 仅允许单个所有者。外部方法依次为 0 申请、1 装载、2 启动、3 运行指定 vCPU、4 停止并归还、5 触发门铃、6 读取计数。vCPU 只能使用这次 RM 返回的能力，用户不传物理地址或任意 HVC 编号。输入为可信管理员和可信来宾，尚未做面向恶意来宾的隔离审计。不要用作多用户服务。

## 创建和销毁

[Live.hpp](kernel/Live.hpp) 负责固定内存。头 64 MiB 按顺序承载 Image、设备树与可选 initramfs。其余内存以物理页编号位图去重，按连续长度分组选择，拒绝提交超过 4096 个区间的主内存。内存压力下可多固定最多 1536 MiB 候选页直到关机，只借出配置的主内存，另共享 4 MiB。VMExtraMiB 是候选页额外开销，VMAlternateMiB 是主内存中通过另一个内核分配器取得的部分。后者最多 512 MiB，依赖当前系统仍提供的已弃用 IOMallocContiguous 和 IOFreeContiguous，物理地址从 IOMemoryDescriptor 查询。版本迁移需复核。不能在未确认固件返回权限时将物理页交还 XNU。

[RM](kernel/Rm.hpp) 每次只发送一条请求，验证序列号和操作码，处理异步通知。分配 VMID 后以 MEM_LEND 和 MEM_APPEND 分批借出，每次至多 12 个范围。用 MEM_SHARE 单独共享 DMA 池。配置、初始化、读取 4 个 vCPU 与门铃能力后启动。没有将主内存映射给 VMM。RPC 超时上限为 5 秒，超时不重放，不确定的资源进入隔离状态，此时需重启恢复。每个 vCPU 由一个 pthread 代理，HVC 在锁外执行，批处理重试和抢占，MMIO 退出返回用户态。关闭时等待在途调用结束，按 VM_EXITED 或主动停止、复位、收回共享区和借出区、释放 VMID 的顺序清理。SIGKILL 走内核客户端关闭逻辑。

## 输入输出和电源

[设备树](linux/tree.py) 中三个 virtio-mmio 设备使用同一 SPI 16 和 restricted-dma-pool。主内存 GPA 从 0x80000000 开始，2 GiB 配置的共享池正好从 4 GiB 开始。[设备层](user/virtio.h) 处理 split ring、只读块设备、控制台和网卡。初始串口用 8250，快速模式降低日志等级。根盘在宿主只读 mmap，来宾直读不会清空宿主页缓存。[网络](user/network.h) 接入 libslirp 4.9.1，关闭宿主回环访问。IPv4 来宾 192.0.2.2，网关 192.0.2.1。没有桥接、入站端口或持久化卷。仅用于实验。

VMM 运行时登记名为 Erhai Linux VM is running 的 PreventSystemSleep 断言。手动睡眠可能仍被系统执行，断言本身不能证明拒绝或恢复。睡眠脚本记录 machdep.sm8750_sleep 计数、启动会话、内存哨兵与配对心跳，结束时用 SIGTERM 关闭 VMM。

## 参考与范围

* [任务和验收](https://github.com/yzddmr6/onepluspad-2pro-macos/issues/500) 与 [移植仓库](https://github.com/yzddmr6/onepluspad-2pro-macos/tree/8ba1bacd308cd8c9f370867ffa0f331450a854c4)。
* [linux-sm8750 的 Gunyah 驱动](https://github.com/yzddmr6/linux-sm8750/tree/e87020348141086978e542fcd9661fbf4359e82a/drivers/virt/gunyah) 提供 RM 操作及设备协议参考。
* [UniXNU-Gunyah](https://github.com/TongHuaQWQ/UniXNU-Gunyah/tree/b3cdb05c41386d80d50adcb38df091cdad49187f) 提供异平台 Gunyah 实现参考。[GunyahVM](https://github.com/yzddmr6/GunyahVM/tree/d3b352e30be064fea37b225c92444a9c222584e1) 用于对照。
* 本原型没有实现 Hypervisor.framework、Virtualization.framework、GPU 加速、快照、迁移和多虚拟机。对外发布前还需评审用户客户端、映射寿命、故障隔离、系统睡眠和内存压力下的行为。
