// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <mach/mach_error.h>
#include <mach/mach.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <poll.h>
#include <IOKit/IOKitLib.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <pthread.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <stdatomic.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/event.h>
#include <sys/time.h>
typedef uint64_t U;
#define MB (1ULL << 20)
static io_connect_t vm;
static pthread_mutex_t io = PTHREAD_MUTEX_INITIALIZER;
static atomic_int done;
static _Atomic(U) untilIO;
static volatile sig_atomic_t intr;
static U baseTime;
static int cores, mem, pool, seconds;
static uint8_t *shared;
static mach_vm_size_t mapped;
static U now(void) { return clock_gettime_nsec_np(CLOCK_MONOTONIC); }
static double ms(void) { return (now() - baseTime) * 1e-6; }
static int call(unsigned sel, const U *args, unsigned na, U *out, unsigned no) {
    uint32_t n = no;
    kern_return_t kr = IOConnectCallScalarMethod(vm, sel, args, na, out, &n);
    if (kr || n != no) {
        fprintf(stderr, "selector %u: %x (%s) count=%u\n", sel, kr, mach_error_string(kr), n);
        return -1;
    }
    return 0;
}
static int load(const char *path, U off, U max) {
    struct stat st;
    int f = open(path, O_RDONLY);
    if (f < 0 || fstat(f, &st) || st.st_size <= 0 || (U)st.st_size > max) {
        perror(path);
        if (f >= 0)
            close(f);
        return -1;
    }
    void *data = mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, f, 0);
    close(f);
    if (data == MAP_FAILED) {
        perror(path);
        return -1;
    }
    int r = call(1, (U[]){off, (U)data, (U)st.st_size}, 3, NULL, 0);
    munmap(data, st.st_size);
    return r;
}
static int lifecycle(int sel) {
    U out[8] = {};
    int r = call(sel, NULL, 0, out, 8);
    fprintf(stderr,
            "VM %.2f ms %s ok=%llu stage=%llu err=%llu rm=%llu op=%llx cpus=%llu bell=%llu rpc=%llu\n",
            ms(), sel == 2 ? "start" : "release", out[0], out[1], out[2], out[3], out[4], out[5], out[6],
            out[7]);
    if (sel == 2)
        cores = (int)out[5];
    return r || !out[0];
}
static void onint(int sig) {
    (void)sig;
    intr = 1;
}
static char line[2048], input[4096];
static unsigned pos, ip, ilen;
static int proof, interactive, have_shell;
static void memstat(const char *stage) {
    vm_statistics64_data_t m = {0};
    mach_msg_type_number_t n = HOST_VM_INFO64_COUNT;
    if (host_statistics64(mach_host_self(), HOST_VM_INFO64, (host_info64_t)&m, &n) == KERN_SUCCESS) {
        fprintf(stderr, "mem %s free=%u inactive=%u wired=%u page=%lu\n", stage, m.free_count,
                m.inactive_count, m.wire_count, vm_page_size);
    }
}
static unsigned char regs[8], fifo;
static const char *script;
static void putch(unsigned char c) {
    putchar(c);
    if (c == '\r')
        return;
    if (c != '\n' && pos < sizeof(line) - 1) {
        line[pos++] = c;
        return;
    }
    line[pos] = 0;
    if (!strcmp(line, "ERHAI_SHELL")) {
        have_shell = 1;
        fprintf(stderr, "shell_ms=%.2f\n", ms());
    }
    if (!strcmp(line, "ERHAI_SHELL") && script) {
        ilen = snprintf(input, sizeof input, "%s\r", script);
        if (ilen >= sizeof input) {
            ilen = 0;
            atomic_store(&done, 3);
        }
    }
    if (!strcmp(line, "ERHAI_RESULT_5050"))
        proof = 1;
    if (!strcmp(line, "ERHAI_DONE"))
        atomic_store(&done, 1);
    if (strstr(line, "Kernel panic - not syncing"))
        atomic_store(&done, 3);
    pos = 0;
}
static U uart(unsigned reg, bool wr, U val) {
    if (reg >= 8)
        return 0;
    if (wr) {
        if (reg == 0 && !(regs[3] & 128))
            putch((unsigned char)val);
        else if (reg == 2)
            fifo = val & 1 ? 0xc0 : 0;
        else
            regs[reg] = val;
        return 0;
    }
    if (reg == 5)
        return 0x60 | (ip < ilen);
    if (reg == 6)
        return 0xb0;
    if (reg == 2)
        return fifo | ((regs[1] & 1 && ip < ilen) ? 4 : ((regs[1] & 2) ? 2 : 1));
    if (reg == 0 && !(regs[3] & 128))
        return ip < ilen ? (unsigned char)input[ip++] : 0;
    return regs[reg];
}
#include "virtio.h"
#include "network.h"
struct cpu {
    unsigned id;
    U calls, rd, wr, idle, active;
    pthread_t th;
};
static struct cpu cpus[4];
static void *run(void *arg) {
    struct cpu *c = arg;
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INITIATED, 0);
    U resume = 0;
    U submittedUntil = 0;
    unsigned idleStreak = 0;
    while (!intr && !atomic_load(&done)) {
        if (c->id == 0 && net) {
            pthread_mutex_lock(&io);
            pump();
            if (interactive && have_shell && ip == ilen) {
                struct pollfd pf = {STDIN_FILENO, POLLIN, 0};
                if (poll(&pf, 1, 0) > 0 && (pf.revents & POLLIN)) {
                    ssize_t got = read(STDIN_FILENO, input, sizeof input);
                    if (got > 0) {
                        ip = 0;
                        ilen = (unsigned)got;
                        process(&devices[1], 0);
                    }
                }
            }
            pthread_mutex_unlock(&io);
        }
        U out[5] = {};
        U begin = now();
        if (begin - baseTime > (U)seconds * 1000000000ULL) {
            atomic_store(&done, 2);
            break;
        }
        if (call(3, (U[]){c->id, resume}, 2, out, 5)) {
            atomic_store(&done, 3);
            break;
        }
        c->active += now() - begin;
        ++c->calls;
        if (out[0] == (U)-2)
            continue;
        resume = 0;
        U state = out[1], addr = out[2], width = out[3], value = out[4];
        if (out[0])
            goto fail;
        if (state == 0)
            continue;
        if (state == 1 || state == 3 || state == 8 || (state == 2 && c->id)) {
            c->idle++;
            // The guest routes the shared interrupt to CPU0. Give it and
            // the issuer a short poll window, then back off on idle CPUs.
            U deadline = c->id ? submittedUntil : atomic_load_explicit(&untilIO, memory_order_relaxed);
            if (now() >= deadline) {
                if (idleStreak < 32) ++idleStreak;
                usleep(idleStreak < 32 ? 60 : c->id ? 400 : 150);
            }
            continue;
        }
        idleStreak = 0;
        if (state == 2 || state == 256) {
            atomic_store(&done, 1);
            break;
        }
        if (state != 4 && state != 5)
            goto fail;
        if (state == 4)
            c->rd++;
        else
            c->wr++;
        // Most split-ring completions arrive before a host sleep can return.
        if (state == 5 && addr == 0xa000050) {
            submittedUntil = now() + 200000;
            atomic_store_explicit(&untilIO, submittedUntil, memory_order_relaxed);
        }
        pthread_mutex_lock(&io);
        if (addr >= 0x9000000 && addr < 0x9000100)
            resume = uart((addr - 0x9000000) >> 2, state == 5, value);
        else if (shared && addr >= 0xa000000 && addr < 0xa003000)
            resume = accessDevice((addr - 0xa000000) >> 12, addr & 4095, state == 5, value, width);
        else if (c->rd + c->wr < 10)
            fprintf(stderr, "unhandled mmio %llx w%llu\n", addr, width);
        pthread_mutex_unlock(&io);
        continue;
    fail:
        fprintf(stderr, "CPU%u hyp=%llx state=%llu addr=%llx width=%llu data=%llx\n", c->id, out[0], state,
                addr, width, value);
        atomic_store(&done, 3);
    }
    return NULL;
}
int main(int argc, char **argv) {
    if (argc < 5) {
        fprintf(stderr, "usage: vmm memoryMiB dmaMiB tree.dtb timeout_s [command]\n");
        return 2;
    }
    mem = atoi(argv[1]);
    pool = atoi(argv[2]);
    seconds = atoi(argv[4]);
    if (mem < 64 || mem > 2048 || pool < 0 || seconds <= 0)
        return 2;
    script = argc > 5 ? argv[5] : "uname -a; echo ERHAI_RESULT_$((100*101/2)); sync; poweroff -f";
    interactive = !strcmp(script, "-");
    if (interactive)
        script = NULL;
    IOPMAssertionID assertion = 0;
    IOReturn ar = IOPMAssertionCreateWithName(kIOPMAssertionTypePreventSystemSleep, kIOPMAssertionLevelOn,
                                              CFSTR("Erhai Linux VM is running"), &assertion);
    fprintf(stderr, "power assertion=%x\n", ar);
    if (ar != kIOReturnSuccess)
        return 1;
    setvbuf(stdout, NULL, _IONBF, 0);
    signal(SIGINT, onint);
    signal(SIGTERM, onint);
    io_service_t service =
        IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("ErhaiGunyah"));
    if (!service) {
        IOPMAssertionRelease(assertion);
        fprintf(stderr, "ErhaiGunyah missing\n");
        return 1;
    }
    kern_return_t kr = IOServiceOpen(service, mach_task_self(), 0, &vm);
    IOObjectRelease(service);
    if (kr) {
        IOPMAssertionRelease(assertion);
        fprintf(stderr, "open: %x %s\n", kr, mach_error_string(kr));
        return 1;
    }
    baseTime = now();
    int status = 1;
    U info[4];
    if (call(6, NULL, 0, info, 4))
        goto end;
    fprintf(stderr, "before opened=%llu cleaned=%llu quarantine=%llu id=%llu\n", info[0], info[1], info[2],
            info[3]);
    U counts[2];
    memstat("before");
    if (call(0, (U[]){mem, pool}, 2, counts, 2))
        goto end;
    fprintf(stderr, "VM %.2f ms %d MiB buffers=%llu sg=%llu\n", ms(), mem, counts[0], counts[1]);
    if (load("Image", 0, 24 * MB) || load(argv[3], 24 * MB, 65536) || load("ramfs.gz", 32 * MB, 32 * MB))
        goto cleanup;
    if (lifecycle(2) || cores < 1 || cores > 4)
        goto cleanup;
    if (pool) {
        mach_vm_address_t ptr = 0;
        kr = IOConnectMapMemory64(vm, 1, mach_task_self(), &ptr, &mapped, kIOMapAnywhere);
        if (kr || mapped != pool * MB) {
            fprintf(stderr, "map: %x size=%llu\n", kr, mapped);
            goto cleanup;
        }
        shared = (uint8_t *)ptr;
    }
    if (pool) {
        int fd = open("root.img", O_RDONLY);
        if (fd >= 0) {
            struct stat st;
            if (fstat(fd, &st) || st.st_size <= 0) {
                close(fd);
                goto cleanup;
            }
            diskSize = st.st_size;
            disk = mmap(NULL, diskSize, PROT_READ, MAP_PRIVATE, fd, 0);
            close(fd);
            if (disk == MAP_FAILED) {
                disk = NULL;
                goto cleanup;
            }
        }
    }
    if (pool && netStart())
        goto cleanup;
    int n = 0;
    for (; n < cores; n++) {
        cpus[n].id = n;
        if (pthread_create(&cpus[n].th, NULL, run, cpus + n)) {
            atomic_store(&done, 3);
            break;
        }
    }
    for (int j = 0; j < n; j++) {
        struct cpu *c = cpus + j;
        pthread_join(c->th, NULL);
        fprintf(stderr, "cpu%d calls=%llu reads=%llu writes=%llu idle=%llu inRun=%.2fms\n", j, c->calls,
                c->rd, c->wr, c->idle, c->active * 1e-6);
    }
    fprintf(stderr, "VM %.2f ms done=%d proof=%d\n", ms(), atomic_load(&done), proof);
    status = !((proof || (interactive && have_shell)) && done == 1);
cleanup:
    if (net) {
        slirp_cleanup(net);
        fprintf(stderr, "network tx=%u rx=%u drops=%u\n", netTX, netRX, drops);
    }
    if (disk)
        munmap(disk, diskSize);
    fprintf(stderr, "blk=%llu bytes=%llu console=%llu net=%llu bells=%u hvc=%d\n", devices[0].ops,
            devices[0].bytes, devices[1].ops, devices[2].ops, bellCount, consoleOn);
    if (shared)
        IOConnectUnmapMemory64(vm, 1, mach_task_self(), (mach_vm_address_t)shared);
    if (lifecycle(4))
        status = 1;
end:
    IOServiceClose(vm);
    memstat("after");
    IOPMAssertionRelease(assertion);
    return status;
}
