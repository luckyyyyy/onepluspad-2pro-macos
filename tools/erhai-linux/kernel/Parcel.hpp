// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include <IOKit/IOBufferMemoryDescriptor.h>
namespace erhai {
#include "Guest.inc"
// A single wired extent, never mapped into a process. A timeout does not
// prove ownership returned: the caller must retain the descriptor in that case.
class Parcel {
    IOBufferMemoryDescriptor *buffer = nullptr;
    bool wired = false;
    void *ptr = nullptr;
    Word pa = 0;

  public:
    static constexpr unsigned bytes = 2U << 20;
    Word acquire() {
        const auto flags = IOOptionBits(kIODirectionInOut) | IOOptionBits(kIOMemoryPhysicallyContiguous);
        buffer =
            IOBufferMemoryDescriptor::inTaskWithPhysicalMask(kernel_task, flags, bytes, 0xffffff000ULL);
        if (!buffer || buffer->prepare() != kIOReturnSuccess)
            return 0;
        wired = true;
        IOByteCount len = 0;
        pa = buffer->getPhysicalSegment(0, &len, kIOMemoryMapperNone);
        ptr = buffer->getBytesNoCopy();
        if (!ptr || len < bytes || !pa || (pa & 4095) || pa > ((1ULL << 36) - bytes))
            return 0;
        bzero(ptr, bytes);
        // This is normal memory. Complete writes before changing ownership.
        asm volatile("dsb sy" ::: "memory");
        return pa;
    }
    void populate(uint32_t limit) {
        static_assert(sizeof(guestCode) == 40 && guestCode[36] == 100 && sizeof(guestTree) <= 65536);
        memcpy(ptr, guestCode, sizeof(guestCode));
        memcpy(static_cast<uint8_t *>(ptr) + sizeof(guestCode) - sizeof(limit), &limit, sizeof(limit));
        memcpy(static_cast<uint8_t *>(ptr) + 0x100000, guestTree, sizeof(guestTree));
        Word ctr;
        asm volatile("mrs %0,ctr_el0" : "=r"(ctr));
        Word line = 4ull << ((ctr >> 16) & 15);
        for (Word a = Word(ptr); a < Word(ptr) + bytes; a += line)
            asm volatile("dc civac, %0" ::"r"(a) : "memory");
        asm volatile("dsb sy" ::: "memory");
    }
    bool check() {
        // Called only after a matched, successful reclaim. No assumptions
        // about contents preserved by the RM. Exercise each returned page.
        volatile uint32_t *p = static_cast<volatile uint32_t *>(ptr);
        for (unsigned i = 0; i < bytes / 4; i += 1024)
            p[i] = 0x51000000U + i;
        asm volatile("dsb sy" ::: "memory");
        for (unsigned i = 0; i < bytes / 4; i += 1024)
            if (p[i] != 0x51000000U + i)
                return false;
        bzero(ptr, bytes);
        return true;
    }
    void close() {
        if (wired)
            buffer->complete();
        if (buffer)
            buffer->release();
    }
};
} // namespace erhai
