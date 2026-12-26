// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "Rm.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace erhai;
struct TestRam {
    static constexpr unsigned bytes = 0x200000;
    Word acquire() { return 0x140000000ULL; }
    bool prepared = false, checked = false;
    unsigned rounds = 0;
    void populate(uint32_t n) {
        assert(n == 100 + rounds++);
        prepared = true;
    }
    bool check() { return checked = true; }
};
struct Proxy {
    enum Case {
        Normal,
        Delayed,
        LostStart,
        BadSum,
        NoResource,
        NoStop,
        WrongVm,
        TxFailure,
        Rejected
    } scenario;
    unsigned count = 0, state = 0, waiting = 0;
    Word clock = 0;
    uint32_t seq = 0, op = 0, delay = 0;
    Word answer = 5050;
    Word now() { return clock += 100; }
    Word ns(Word v) { return v; }
    void pause(unsigned) { clock += 30000; }
    Result identify() { return {0x5100000000008001, 0}; }
    Word run(Word cap, Exit &out) {
        assert(cap == 0x1234567887654321ULL && state == 2);
        out = {5, 0x09000000, 4, scenario == BadSum ? 5051ULL : answer};
        return 0;
    }
    Result send(Word q, const void *data, Word len) {
        constexpr uint32_t order[] = {getSelf, allocate, lend,    configure, initialize, resources,
                                      launch,  stopVM,   resetVM, reclaim,   release};
        auto b = static_cast<const uint32_t *>(data);
        assert(b[1] == order[count ? (count - 1) % 10 + 1 : 0] && q == 7);
        ++count;
        op = b[1];
        seq = b[0] >> 16;
        if (op == lend)
            assert(b[5] == 0x70011);
        if (op == configure) {
            assert(len == 48 && b[2] == 17 && b[3] == 42 && b[8] == 0x100000 && b[10] == 65536);
            for (int i : {4, 5, 6, 7, 9, 11})
                assert(!b[i]);
        }
        if (op == stopVM)
            assert(len == 16 && b[2] == 0x10011 && b[3] == 3);
        if (op == reclaim)
            assert(state == 11 && b[2] == 42);
        if (op == configure && scenario == TxFailure)
            return {61, 0};
        return {0, 0};
    }
    Result recv(Word q, void *data, Word len) {
        assert(q == 8 && len == 240);
        auto b = static_cast<uint32_t *>(data);
        if (op == launch && scenario == Delayed && delay++ < 900)
            return {60, 0};
        if (op == launch && scenario == LostStart)
            return {60, 0};
        if (waiting) {
            if (scenario == NoStop)
                return {60, 0};
            state = waiting;
            waiting = 0;
            b[0] = 0x321;
            b[1] = state == 9 ? 0x56100001 : 0x56100008;
            b[2] = scenario == WrongVm ? 55 : 17;
            b[3] = state;
            return {0, 16};
        }
        b[0] = seq << 16 | 0x221;
        b[1] = op;
        b[2] = 0;
        if (op == configure && scenario == Rejected) {
            b[2] = 6;
            return {0, 12};
        }
        if (op == getSelf || op == allocate || op == lend) {
            b[3] = op == getSelf ? 3 : op == allocate ? 17 : 42;
            return {0, 16};
        }
        if (op == resources) {
            b[3] = 1;
            b[4] = scenario == NoResource ? 1 : 4;
            b[7] = 0x87654321;
            b[8] = 0x12345678;
            return {0, 60};
        }
        if (op == launch) {
            state = 2;
            if (count > 11)
                answer += 100 + (count - 1) / 10;
        }
        if (op == stopVM)
            waiting = 9;
        if (op == resetVM)
            waiting = 11;
        return {0, 12};
    }
};
int main() {
    uint8_t adt[40] = {};
    adt[7] = 7;
    adt[15] = 8;
    for (auto scenario : {Proxy::Normal, Proxy::Delayed, Proxy::LostStart, Proxy::BadSum, Proxy::NoResource,
                          Proxy::NoStop, Proxy::WrongVm, Proxy::TxFailure, Proxy::Rejected}) {
        Proxy p{scenario};
        Metrics m;
        TestRam mem;
        Client<Proxy> c(p, m);
        bool ok = c.probe(adt, 40, 1, mem, true, true);
        assert(ok == (scenario == Proxy::Normal || scenario == Proxy::Delayed));
        assert(mem.prepared);
        if (scenario == Proxy::LostStart)
            assert(m.failingOp == launch && m.submitted == 7 && m.completed == 6 &&
                   m.error == Error::Expired);
        if (ok || scenario == Proxy::BadSum) {
            assert(m.completed == 11 && m.stopped == 1 && m.resets == 1 && mem.checked && !m.outstanding &&
                   !m.retained);
        } else
            assert(!mem.checked && m.retained == TestRam::bytes && m.outstanding == 17);
    }
    Proxy p{Proxy::Normal};
    Metrics m;
    TestRam mem;
    Client<Proxy> c(p, m);
    assert(c.probe(adt, 40, 20, mem, true, true));
    assert(m.matched == 20 && m.resets == 20 && m.stopped == 20 && m.completed == 201 &&
           m.exitData == 7140 && mem.rounds == 20);
    puts("PASS: one vCPU, MMIO result, stop/reset sequencing, rejected and lost operations");
}
