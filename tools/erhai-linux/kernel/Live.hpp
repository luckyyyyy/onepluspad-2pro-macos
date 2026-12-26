// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOUserClient.h>
#include <sys/systm.h>
#include "Hvc.hpp"
#include "Select.hpp"
namespace erhai {
constexpr unsigned MiB = 1u << 20, maxSpans = 2048, maxRanges = 65536;
struct Extent {
    IOMemoryDescriptor *buf;
    void *privateBlock;
    // Split large physical allocations between IOKit buffer and kernel
    // allocations to avoid exhausting one kernel virtual address arena.
    // This API is legacy. Never request the deprecated 32-bit DMA address.
    bool privateRun(unsigned n) {
        why = 1;
        privateBlock = IOMallocContiguous(n, 4096, nullptr);
        if (!privateBlock)
            return false;
        data = nullptr;
        range = {0, n};
        bzero(privateBlock, n);
        buf = IOMemoryDescriptor::withAddressRange(
            Word(privateBlock), n, IOOptionBits(kIODirectionInOut) | IOOptionBits(kIOMemoryMapperNone),
            kernel_task);
        if (!buf || buf->prepare() != kIOReturnSuccess) {
            if (buf) {
                buf->release();
                buf = nullptr;
            }
            drop();
            return false;
        }
        IOByteCount len = 0;
        Word pa = buf->getPhysicalSegment(0, &len, kIOMemoryMapperNone);
        if (!pa || pa % 4096 || pa > ((1ULL << 36) - n) || len < n) {
            drop();
            return false;
        }
        range.base = pa;
        why = 0;
        return true;
    }
    uint8_t *data;
    Range range;
    unsigned why;
    bool create(unsigned n, bool shared, bool hidden = false, bool linear = true, bool pageable = false) {
        why = 1;
        IOOptionBits flags = IOOptionBits(kIODirectionInOut) | IOOptionBits(kIOMemoryMapperNone);
        if (linear || shared)
            flags |= kIOMemoryPhysicallyContiguous;
        if (shared)
            flags |= kIOMemoryKernelUserShared;
        // The kernel owns the data buffers. The interior region only needs
        // zeroed wired pages, not a host-accessible kernel pointer.
        if (hidden && pageable) {
            // Allocate private pages backed by an anonymous memory object.
            // prepare() below wires them, without allocating kernel virtual
            // addresses for gigabytes that XNU never dereferences.
            flags = IOOptionBits(kIODirectionInOut) | IOOptionBits(kIOMemoryMapperNone) | kIOMemoryPageable;
            buf = IOBufferMemoryDescriptor::inTaskWithOptions(nullptr, flags, n, 4096);
        } else {
            buf = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(hidden ? nullptr : kernel_task, flags, n,
                                                                   0xffffff000ULL);
        }
        if (!buf)
            return false;
        why = 2;
        if (buf->prepare() != kIOReturnSuccess) {
            buf->release();
            buf = nullptr;
            return false;
        }
        IOByteCount len = 0;
        Word pa = buf->getPhysicalSegment(0, &len, kIOMemoryMapperNone);
        data = hidden
                   ? nullptr
                   : static_cast<uint8_t *>(static_cast<IOBufferMemoryDescriptor *>(buf)->getBytesNoCopy());
        why = !pa ? 3 : pa % 4096 ? 4 : pa > ((1ULL << 36) - n) ? 5 : len < n ? 6 : 7;
        if (!pa || pa % 4096 || pa > ((1ULL << 36) - n) || (shared && len < n) || (!hidden && !data)) {
            drop();
            return false;
        }
        why = 0;
        range = {pa, n};
        if (data)
            bzero(data, n);
        return true;
    }
    void flush() {
        if (!data)
            return;
        Word ctr;
        asm volatile("mrs %0,ctr_el0" : "=r"(ctr));
        Word line = 4ull << ((ctr >> 16) & 15);
        for (Word a = Word(data); a < Word(data) + range.bytes; a += line)
            asm volatile("dc civac, %0" ::"r"(a) : "memory");
        asm volatile("dsb sy" ::: "memory");
    }
    Word drop() {
        Word completed = 0;
        if (buf) {
            // A failed complete leaves ownership of the wire uncertain.
            // Preserve both the descriptor and its backing until reboot.
            if (buf->complete() != kIOReturnSuccess)
                return 0;
            completed = range.bytes;
            buf->release();
            buf = nullptr;
        }
        if (privateBlock) {
            IOFreeContiguous(privateBlock, range.bytes);
            privateBlock = nullptr;
        }
        data = nullptr;
        return completed;
    }
};
// One owner per physical RM queue. These records remain resident even after
// the task dies, until all permissions have been returned by the hypervisor.
struct Live {
    Extent spans[maxSpans], dma;
    IOBufferMemoryDescriptor *table;
    Range *sg;
    uint32_t count, nsg, mb, handles[2], active;
    uint16_t sequence;
    Word caps[4], bell, releasedBytes;
    unsigned cores;
    bool handed[2], configured, initialized, started, uncertain;
    Hvc hyp;
    Metrics stats;
    uint8_t desc[40];
    void *owner;
    IOLock *lock;
    unsigned openCount, cleanCount, failCode, remain, lastBlock, extra, alt;
    bool add(Word pa, Word len) {
        if (nsg && sg[nsg - 1].base + sg[nsg - 1].bytes == pa)
            sg[nsg - 1].bytes += len;
        else {
            if (nsg == maxRanges) {
                failCode = 26;
                return false;
            }
            sg[nsg++] = {pa, len};
        }
        return true;
    }
    bool reserve(unsigned size, unsigned pool) {
        if (size < 64 || size > 2048 || size % 2 || (pool && pool != 2 && pool != 4 && pool != 8))
            return false;
        releasedBytes = 0;
        failCode = 1;
        remain = lastBlock = extra = alt = 0;
        stats = Metrics{};
        stats.stage = Stage::Memory;
        table = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task, kIODirectionInOut,
                                                            maxRanges * sizeof(Range) + 2 * MiB, 4096);
        if (!table)
            return false;
        sg = static_cast<Range *>(table->getBytesNoCopy());
        if (!sg)
            return false;
        failCode = 2;
        if (pool && !dma.create(pool * MiB, true)) {
            uncertain = dma.buf != nullptr;
            return false;
        }
        // The first 64 MiB carry the Image, DTB and initrd in this order.
        // No byte in the remaining anonymous guest RAM is host-addressed.
        // A bit per possible PFN lets us coalesce those pages in PA order.
        Word *bits = reinterpret_cast<Word *>(sg + maxRanges);
        bzero(bits, 2 * MiB);
        unsigned left = size * MiB, hint = 8 * MiB;
        bool linear = true, pageable = false, allowPrivate = true;
        unsigned prefix = 0;
        while (left) {
            bool hidden = size * MiB - left >= 64 * MiB;
            unsigned ceiling = hidden ? left : left - (size - 64) * MiB;
            unsigned block = hint > ceiling ? ceiling : hint;
            remain = left;
            lastBlock = block;
            failCode = 3;
            if (count == maxSpans)
                return false;
            Extent &a = spans[count];
            bool alternate = false;
            if (hidden && linear && size >= 1024 && alt < 512 && allowPrivate) {
                alternate = a.privateRun(block);
                if (alternate)
                    alt += block / MiB;
                else
                    allowPrivate = false;
            }
            if (!alternate && (a.buf || !a.create(block, false, hidden, linear, pageable))) {
                if (a.buf) {
                    uncertain = true;
                    return false;
                }
                if (linear && block > MiB) {
                    hint = block / 2;
                    continue;
                }
                if (linear) {
                    linear = false;
                    hint = 8 * MiB;
                    continue;
                }
                if (hidden && !pageable) {
                    pageable = true;
                    hint = 8 * MiB;
                    continue;
                }
                failCode = (hidden ? 30 : 10) + a.why;
                return false;
            }
            ++count;
            for (unsigned off = 0; off < block;) {
                IOByteCount len = 0;
                Word pa = a.buf->getPhysicalSegment(off, &len, kIOMemoryMapperNone);
                if (len > block - off)
                    len = block - off;
                if (!pa || pa % 4096 || !len || len % 4096 || pa > ((1ULL << 36) - len)) {
                    failCode = !pa ? 21 : pa % 4096 ? 22 : !len ? 23 : len % 4096 ? 24 : 25;
                    return false;
                }
                if (hidden) {
                    for (Word p = pa >> 12, end = (pa + len) >> 12; p < end; p++)
                        bits[p >> 6] |= Word(1) << (p & 63);
                } else if (!add(pa, len))
                    return false;
                off += unsigned(len);
            }
            left -= block;
            if (!left) {
                if (!extra)
                    prefix = nsg;
                nsg = prefix;
                failCode = 28;
                bool selected = selectRuns(bits, 1u << 18, (size - 64) * 256, [&](unsigned p, unsigned n) {
                    if (nsg >= 4096)
                        return false;
                    sg[nsg++] = {Word(p) << 12, Word(n) << 12};
                    return true;
                });
                if (selected && (nsg <= 1024 || extra >= 256 || size < 512))
                    break;
                if (size < 512 || extra >= 1536)
                    return false;
                // Grow the candidate set in bounded steps. Only the selected
                // pages are lent. The remaining pins share the VM lifetime.
                unsigned step = extra < 512 ? 64 : 128;
                extra += step;
                left = step * MiB;
                hint = 8 * MiB;
                linear = false;
                pageable = true;
            }
        }
        Word total = 0;
        for (unsigned i = 0; i < nsg; i++)
            total += sg[i].bytes;
        if (total != size * MiB) {
            failCode = 27;
            return false;
        }
        // Stop before sending any RPC if fragmentation would overload the
        // single-queue resource manager. Caller may retry after reclaim.
        if (nsg > 4096) {
            failCode = 28;
            return false;
        }
        mb = size;
        ++openCount;
        return true;
    }
    bool load(Word off, Word addr, Word len) {
        constexpr Word loadLimit = 64 * MiB;
        if (!mb || !stats.imageWritable(uncertain) || started || handed[0] || !len ||
            off >= loadLimit || len > loadLimit - off || addr + len < addr)
            return false;
        for (unsigned i = 0; i < count && len; ++i) {
            auto &a = spans[i];
            if (off >= a.range.bytes) {
                off -= a.range.bytes;
                continue;
            }
            Word n = a.range.bytes - off;
            if (n > len)
                n = len;
            if (!a.data || copyin(addr, a.data + off, n))
                return false;
            off = 0;
            len -= n;
            addr += n;
        }
        return !len;
    }
    bool rpc(Client<Hvc> &c, Stage st, unsigned op, uint32_t &id, const Range *r = nullptr, unsigned n = 0,
             bool more = false) {
        stats.stage = st;
        bool ok = c.call(op, id, 0, 0, r, n, more);
        sequence = c.seq;
        if (!ok) {
            stats.failingOp = op;
            if (stats.error != Error::Tx && stats.error != Error::Rejected && stats.error != Error::NoVcpu)
                uncertain = true;
        }
        return ok;
    }
    bool boot() {
        if (!mb || stats.outstanding || uncertain || started)
            return false;
        Client<Hvc> c(hyp, stats);
        c.seq = sequence;
        auto id = hyp.identify();
        stats.api = id.code;
        if ((id.code & 65535) != 0x8001 || !c.q.decode(desc, 40, stats))
            return false;
        if (!rpc(c, Stage::Self, getSelf, stats.host))
            return false;
        for (unsigned i = 0; i < count; i++)
            spans[i].flush();
        if (dma.buf)
            dma.flush();
        auto &guest = stats.outstanding;
        if (!rpc(c, Stage::Allocate, allocate, guest))
            return false;
        for (unsigned i = 0; i < nsg;) {
            unsigned n = nsg - i > 12 ? 12 : nsg - i;
            if (!rpc(c, Stage::Lend, i ? append : lend, handles[0], sg + i, n, i + n < nsg))
                return false;
            handed[0] = true;
            i += n;
        }
        if (dma.buf) {
            if (!rpc(c, Stage::Lend, share, handles[1], &dma.range, 1))
                return false;
            handed[1] = true;
        }
        c.dtOffset = 24 * MiB;
        if (!rpc(c, Stage::Configure, configure, handles[0]))
            return false;
        configured = true;
        if (!rpc(c, Stage::Init, initialize, guest))
            return false;
        initialized = true;
        if (!rpc(c, Stage::Resources, resources, guest))
            return false;
        for (unsigned i = 0; i < c.cores; i++)
            caps[i] = c.vcpus[i];
        cores = c.cores;
        bell = c.bell;
        if (!rpc(c, Stage::Start, launch, guest))
            return false;
        started = true;
        stats.stage = Stage::Execute;
        return true;
    }
    bool teardown() {
        if (uncertain || active)
            return false;
        auto &guest = stats.outstanding;
        if (guest) {
            Client<Hvc> c(hyp, stats);
            c.seq = sequence;
            if (!c.q.decode(desc, 40, stats))
                return false;
            if (started) {
                // PSCI SYSTEM_OFF may have sent VM_EXITED before userspace closes.
                // Drain already queued notifications before requesting a forced stop.
                for (unsigned i = 0; i < 32 && stats.vmStatus != 9; i++) {
                    Result r = hyp.recv(c.q.rx, c.rx, sizeof(c.rx));
                    if (r.code == emptyQueue)
                        break;
                    if (r.code || r.value < 8 || r.value > sizeof(c.rx))
                        return false;
                    if ((c.rx[0] & 0xffff) == 0x321)
                        c.notification(r.value);
                }
                if (stats.vmStatus != 9) {
                    if (!rpc(c, Stage::Stop, stopVM, guest) && stats.error != Error::Rejected)
                        return false;
                    if (!c.waitStatus(9))
                        return false;
                }
                started = false;
            }
            if (initialized || configured) {
                if (!rpc(c, Stage::Reset, resetVM, guest) || !c.waitStatus(11))
                    return false;
                initialized = configured = false;
            }
            for (int i = 1; i >= 0; --i)
                if (handed[i]) {
                    if (!rpc(c, Stage::Reclaim, reclaim, handles[i]))
                        return false;
                    handed[i] = false;
                }
            if (!rpc(c, Stage::Release, release, guest))
                return false;
            guest = 0;
        }
        while (count) {
            Word bytes = spans[count - 1].drop();
            if (!bytes)
                return false;
            releasedBytes += bytes;
            --count;
        }
        if (dma.buf) {
            Word bytes = dma.drop();
            if (!bytes)
                return false;
            releasedBytes += bytes;
        }
        if (table) {
            table->release();
            table = nullptr;
            sg = nullptr;
        }
        nsg = cores = 0;
        bell = 0;
        if (mb)
            ++cleanCount;
        mb = 0;
        return true;
    }
};
static Live live{};
} // namespace erhai
