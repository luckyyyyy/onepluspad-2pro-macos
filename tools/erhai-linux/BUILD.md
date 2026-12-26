<!-- SPDX-License-Identifier: BSD-2-Clause-Patent -->
# 重建与核对

适用范围为 OPD2413、SM8750、一加平板 2 Pro macOS 移植版 v0.17.0 和 26C91。此版本仅供专用测试机验证，早期连续测试曾出现宿主 panic。不要刷写分区，不要在承载重要任务的设备上启动。源码包不含 Apple 内核、安装包或可刷写镜像。

## 环境与宿主测试

在 Apple Silicon Mac 上测试，使用 Apple Clang 21、macOS SDK 27.3、Python 3.14、Homebrew LLVM 23 和 lld。仅当重建变更过的来宾设备树时需要 dtc。按以下顺序从源码目录执行。使用常规 Python 模式，不能加 -O 或设置 PYTHONOPTIMIZE，因为构建工具含断言检查。

```bash
src="$PWD"
bash tests/run.sh
build=$(mktemp -d)
bash tools/build-user.sh "$build/erhai-virt"
bash tools/compile.sh "$build/ErhaiGunyah.o"
cd "$build"
bash "$src/tools/prepare.sh"
ERHAI_REPO="$build/repo" bash "$src/tests/run.sh"
python3 "$src/tools/link.py" repo kc
cp kc/kernelcollection-persistent.bin .
shasum -a 256 shim.bin kernelcollection-persistent.bin
```

prepare.sh 从上游获取固定版本的板级代码、启动与内核预编译包，按仓库锁定的范围和摘要读取 Apple KernelCache，在独立的 Python 虚拟环境里解压。link.py 生成外部板级配置，原始仓库不需要修改。测试套件包括 C++ 模拟传输、异常分支、ASan、UBSan 和结果校验，提供 ERHAI_REPO 后追加 FDT 解析测试。修改算术程序后运行 `bash tools/guest.sh` 更新已提交的 Guest.inc，重新链接。无 dtc 时只允许复用与固定 DTS 匹配的已有 DTB。

## 临时启动

打包用的是这台测试机对应的 ErhaiRecovery v017-release 目录，其中需有 src/tools/boot-hook.py 及 update 下的 BOOT.BIN、uefi-esp.img、stage0.bin 和 UniXNU.efi。该目录只读。若在另一台 Mac 上打包，将 shim.bin、kernelcollection-persistent.bin 和打包脚本放到独立工作目录。

```bash
release="$HOME/Library/Application Support/ErhaiRecovery/v017-release"
python3 "$src/tools/package.py" "$release" bd8712e7c4d1831dfce666abff88fe63a5f5e213280e43eea955ae889ea63759 6
```

脚本校验原始内核集合摘要、固件尾部、设备树与嵌入载荷。输出为 erhai-virt.img。本机验证只在核对 USB 序列号、唯一设备和镜像摘要后执行 `fastboot -s "$serial" boot erhai-virt.img`。平板从正常系统进入一次性 fastboot 的命令为 `sudo /usr/local/bin/boot-switch next fastboot`，会立即重启。临时镜像不改变默认引导，正常重启回到已安装版本。

模式 6 在宿主启动时只注册服务。用 tools/monitor.py 观察串口，等待 GH500 的 VMM ready 和 SSH 恢复。用 ioreg 检查 ErhaiGunyah 的 Mode 为 6，确认 machdep.erhai_boot_guard 达到健康状态。仅做人工监督的睡眠回归时在打包命令末尾追加 `--wake-test`，该选项将固件自动唤醒时间设为 5 秒，不能用于正常运行或功耗对比。

## Linux 与用户态

在 Apple Silicon 上使用 arm64 Docker、Xcode 及 Homebrew 的 glib、gettext、pcre2、ninja。继续在上面的临时目录操作。

```bash
bash "$src/tools/net-deps.sh"
bash "$src/linux/build.sh" payload
bash "$src/tools/vmm.sh" payload/vmm
cp "$src"/tests/{accept.sh,sleep.sh,benchmark.cmd} payload/
```

Linux 构建从 Debian bookworm 的 linux-source-6.1 开始。保留 Image、root.img、ramfs.gz、disk2048.dtb、fast2048.dtb、vmm 及测试脚本。复制到平板专用私有目录，核对哈希。构建日期、Debian 软件更新、随机磁盘数据及 ext4 UUID 会改变哈希。做对照时两边必须复制同一份 Image 和 root.img。不要从不可信的目录用管理员身份执行 VMM。

```bash
sudo ./vmm 2048 4 disk2048.dtb 60
sudo ./vmm 2048 4 fast2048.dtb 1800 -
sudo bash accept.sh life life
sudo bash accept.sh crash crash >crash.out 2>&1
sudo ./vmm 2048 4 disk2048.dtb 200 "$(cat benchmark.cmd)" >bench.log 2>&1
```

交互行以 `-` 结尾，来宾执行 `poweroff -f` 退出。数字依次为主内存 MiB、共享池 MiB、设备树文件和整机运行时间上限（秒）。时间限制在 HVC 之间检查，无法中止一个卡住的 HVC。只读盘，临时文件放在 /tmp。来宾如需出网执行 `ip route add default via 192.0.2.1`。宿主睡眠回归仅在上述自动唤醒镜像执行 `sudo bash sleep.sh`。把日志目录复制回开发机后用 `python3 tools/stats.py life` 、`python3 tools/crash.py crash` 和 `python3 tools/stats.py crash --prefix recover --count 10` 生成 CSV。脚本对内存漂移超标也返回非零。

## HTTP 回归

普通根盘使用 dash 和 GNU Wget。Debian bookworm 的静态 BusyBox wget 不支持 -T，在这套环境中该参数会触发段错误。BusyBox ash 会优先运行内置命令，换用 dash 使 wget 按 PATH 查找。在独立测试机上运行 `python3 tests/traffic.py <局域网IPv4>`。将 tests/fetch.sh 复制到平板的载荷目录，在没有其他来宾运行时执行 `sudo bash fetch.sh <IPv4>:<端口> fetch.log`。服务只提供五次固定 4 MiB 响应。校验每个响应内容，任何一次失败或未能回收 VM 都返回非零状态。旧根盘可用 `timeout 10 wget -O /tmp/test.bin URL`。
