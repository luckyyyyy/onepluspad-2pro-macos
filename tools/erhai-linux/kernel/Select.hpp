// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
namespace erhai {
// Select disjoint anonymous runs. Descending size classes avoid sorting
// individual physical addresses or allocating from a kernel thread's stack.
template <class U, class F> bool selectRuns(const U *bits, unsigned words, unsigned needed, F emit) {
    static_assert(sizeof(U) == 8, "PFN bitmap requires 64 bit words");
    unsigned upper = ~0u;
    constexpr unsigned classes[] = {512, 128, 32, 8, 4, 2, 1};
    for (unsigned lower : classes) {
        unsigned start = 0, length = 0;
        auto flush = [&]() {
            if (length >= lower && length < upper) {
                unsigned n = length > needed ? needed : length;
                if (!emit(start, n))
                    return false;
                needed -= n;
            }
            length = 0;
            return true;
        };
        for (unsigned i = 0; i < words && needed; ++i) {
            U x = bits[i];
            if (!x && length && !flush())
                return false;
            while (x && needed) {
                unsigned a = unsigned(__builtin_ctzll(x));
                unsigned p = i * 64 + a;
                if (length && start + length != p && !flush())
                    return false;
                if (!needed)
                    break;
                if (!length)
                    start = p;
                U inv = ~(x >> a);
                unsigned n = inv ? unsigned(__builtin_ctzll(inv)) : 64u;
                length += n;
                x = a + n == 64 ? 0 : x & (~U(0) << (a + n));
            }
        }
        if (needed && !flush())
            return false;
        if (!needed)
            return true;
        upper = lower;
    }
    return false;
}
} // namespace erhai
