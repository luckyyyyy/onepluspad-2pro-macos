// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include "Rm.hpp"
#include <IOKit/IOLib.h>
#include <kern/clock.h>
namespace erhai {
// SMCCC 1.1 vendor hypervisor ABI. SM8750 linux-sm8750/arch/arm64/gunyah/gunyah_hypercall.c.
struct Hvc {
    static Result invoke(Word fn, Word a = 0, Word b = 0, Word c = 0, Word d = 0, Exit *out = nullptr) {
        register Word x0 asm("x0") = fn, x1 asm("x1") = a, x2 asm("x2") = b, x3 asm("x3") = c,
                         x4 asm("x4") = d;
        asm volatile("mov x5, xzr\n mov x6, xzr\n mov x7, xzr\n hvc #0"
                     : "+r"(x0), "+r"(x1), "+r"(x2), "+r"(x3), "+r"(x4)
                     :
                     : "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17",
                       "memory", "cc");
        if (out)
            *out = {x1, x2, x3, x4};
        return {x0, x1};
    }
    Word run(Word cpu, Exit &out) { return invoke(0xc6008065, cpu, 0, 0, 0, &out).code; }
    Result identify() { return invoke(0xc6008000); }
    Result send(Word q, const void *p, Word n) { return invoke(0xc600801b, q, n, Word(p), 1); }
    Result recv(Word q, void *p, Word n) { return invoke(0xc600801c, q, Word(p), n); }
    Word now() { return mach_absolute_time(); }
    Word ns(Word ticks) {
        Word n;
        absolutetime_to_nanoseconds(ticks, &n);
        return n;
    }
    void pause(unsigned i) {
        if (i >= 64)
            IOSleep(1);
        else if (i >= 4)
            IODelay(i < 20 ? 5 : 25);
    }
};
} // namespace erhai
