// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "Select.hpp"
#include <cassert>
#include <cstdio>
#include <random>
#include <cstdint>
int main() {
    std::mt19937_64 r(490);
    for (unsigned t = 0; t < 2500; t++) {
        uint64_t b[32] = {};
        unsigned total = 0;
        for (auto &x : b) {
            x = t % 3 == 0 ? ~0ull : t % 3 == 1 ? r() : (r() % 2 ? 0 : ~0ull);
            total += __builtin_popcountll(x);
        }
        uint64_t seen[32] = {};
        unsigned need = r() % 2052, got = 0;
        bool ok = erhai::selectRuns(b, 32, need, [&](unsigned p, unsigned n) {
            assert(n && p + n <= 2048);
            got += n;
            for (unsigned j = p; j < p + n; ++j) {
                uint64_t mask = 1ull << (j & 63);
                assert((b[j / 64] & mask) && !(seen[j / 64] & mask));
                seen[j / 64] |= mask;
            }
            return true;
        });
        assert(ok == (total >= need) && got == (ok ? need : total));
    }
    uint64_t b[] = {1, ~0ull, 7};
    assert(erhai::selectRuns(b, 3, 67, [](unsigned p, unsigned n) { return p == 64 && n == 67; }));
    assert(!erhai::selectRuns(b, 3, 67, [](unsigned, unsigned) { return false; }));
    puts("PASS PFN selection");
}
