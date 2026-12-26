// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <initializer_list>
#include "Rm.hpp"
#include <cassert>
#include <cstdio>
using namespace erhai;
enum Fault {
    Clean,
    BadApi,
    TxError,
    RxError,
    Empty,
    OldSequence,
    Notice,
    Fragment,
    Short,
    Oversize,
    BadSelf,
    Denied,
    Collision,
    LostRelease,
    WrongOp,
    BadHeader
};
struct Fake {
    Fault fault;
    Word clock = 0;
    uint32_t message[3] = {}, calls = 0, reads = 0;
    Word now() { return clock += 50; }
    Word ns(Word t) { return t; }
    void pause(unsigned) { clock += 25000; }
    Word run(Word, Exit &) {
        assert(false);
        return 1;
    }
    Result identify() { return {fault == BadApi ? 0ULL : 0x5100000000008001ULL, 0x10010fff}; }
    Result send(Word q, const void *p, Word n) {
        ++calls;
        assert(q == 7);
        auto a = static_cast<const uint32_t *>(p);
        assert(a[0] == (calls << 16 | 0x121));
        assert(a[1] == (calls == 1 ? getSelf : calls % 2 == 0 ? allocate : release));
        assert(n == (calls == 1 ? 8 : 12));
        if (n == 12)
            assert(a[2] == (calls % 2 ? 17 : 0));
        message[0] = a[0];
        message[1] = a[1];
        return {fault == TxError ? 61ULL : 0ULL, 0};
    }
    Result recv(Word q, void *out, Word limit) {
        ++reads;
        assert(q == 8 && limit == 240);
        auto r = static_cast<uint32_t *>(out);
        if (fault == RxError)
            return {1, 0};
        if (fault == Empty || (fault == LostRelease && calls == 3))
            return {60, 0};
        r[0] = message[0] + 256;
        r[1] = message[1];
        r[2] = 0;
        r[3] = calls == 1 ? 3 : 17;
        if (fault == Denied && calls == 2) {
            r[2] = 3;
            return {0, 12};
        }
        if (fault == OldSequence && reads == 1)
            r[0] -= 65536;
        if (fault == WrongOp && reads == 1)
            r[1] = 0x56000002;
        if (fault == Notice && reads == 1)
            r[0] += 256;
        if (fault == Fragment)
            r[0] |= 1024;
        if (fault == BadHeader)
            r[0] = 0;
        if (fault == BadSelf)
            r[3] = 0;
        if (fault == Collision)
            r[3] = 3;
        if (fault == Short)
            return {0, 7};
        if (fault == Oversize)
            return {0, 241};
        return {0, message[1] == release ? 12ULL : 16ULL};
    }
};
struct Pages {
    void populate(uint32_t) { assert(false); }
    static constexpr unsigned bytes = 2U << 20;
    Word addr = 0x112340000ULL;
    unsigned checks = 0;
    Word acquire() { return addr; }
    bool check() {
        ++checks;
        return true;
    }
};
struct ParcelPort {
    enum Case { OK, Refuse, NoReply, Unclear, ReclaimFailure } scenario;
    uint32_t op = 0, seq = 0;
    Word t = 0;
    Word now() { return t += 100; }
    Word ns(Word ticks) { return ticks; }
    void pause(unsigned) { t += 25000; }
    Word run(Word, Exit &) {
        assert(false);
        return 1;
    }
    Result identify() { return {0x5100000000008001ULL, 0}; }
    Result send(Word q, const void *data, Word n) {
        auto r = static_cast<const uint32_t *>(data);
        assert(q == 7 && r[0] == ((++seq << 16) | 0x121));
        op = r[1];
        if (op == getSelf)
            assert(n == 8);
        else if (op == allocate)
            assert(n == 12 && !r[2]);
        else if (op == lend) {
            assert(n == 48 && !r[2] && !r[3] && r[4] == 1 && r[5] == 0x60011 && r[6] == 1);
            assert(r[7] == 0x12340000 && r[8] == 1 && r[9] == Pages::bytes && !r[10] && !r[11]);
        } else if (op == reclaim)
            assert(n == 16 && r[2] == 0xabcde017 && !r[3]);
        else
            assert(op == release && n == 12 && r[2] == 17);
        return {0, 0};
    }
    Result recv(Word q, void *out, Word n) {
        assert(q == 8 && n == 240);
        auto r = static_cast<uint32_t *>(out);
        r[0] = seq << 16 | 0x221;
        r[1] = op;
        r[2] = 0;
        if (op == lend && scenario == NoReply)
            return {60, 0};
        if (op == lend && scenario == Unclear)
            return {0, 12};
        if ((op == lend && scenario == Refuse) || (op == reclaim && scenario == ReclaimFailure)) {
            r[2] = 3;
            return {0, 12};
        }
        r[3] = op == getSelf ? 3 : op == allocate ? 17 : 0xabcde017;
        return {0, op == release || op == reclaim ? 12ULL : 16ULL};
    }
};
int main() {
    Metrics state{};
    assert(!state.imageWritable(false));
    state.stage = Stage::Memory;
    assert(state.imageWritable(false));
    assert(!state.imageWritable(true));
    state.outstanding = 17;
    assert(!state.imageWritable(false));
    state.stage = Stage::Lend;
    assert(!state.imageWritable(true));
    state.outstanding = 0;
    assert(!state.imageWritable(false));
    state.stage = Stage::Memory;
    state.error = Error::Rx;
    assert(!state.imageWritable(false));
    uint8_t prop[40] = {};
    prop[7] = 7;
    prop[15] = 8;
    auto test = [&](Fault f, unsigned cycles, Error error, int len = 40) {
        Metrics m;
        Fake port{f};
        Client<Fake> c(port, m);
        Pages mem;
        auto ok = c.probe(prop, len, cycles, mem, false);
        assert(ok == (error == Error::None));
        assert(m.error == error);
        if (ok) {
            assert(m.host == 3 && m.cycles == cycles && m.completed == 1 + 2 * cycles &&
                   m.submitted == m.completed && !m.outstanding);
        }
        return m;
    };
    test(Clean, 0, Error::None);
    test(Clean, 20, Error::None);
    test(Clean, 21, Error::Handoff);
    for (int n = 0; n < 40; n++)
        assert(!test(Clean, 0, Error::Handoff, n).submitted);
    prop[15] = 7;
    test(Clean, 0, Error::Handoff);
    prop[15] = 8;
    test(BadApi, 0, Error::Api);
    test(TxError, 0, Error::Tx);
    test(RxError, 0, Error::Rx);
    assert(test(Empty, 0, Error::Expired).submitted == 1);
    assert(test(OldSequence, 2, Error::None).stale == 1);
    assert(test(WrongOp, 2, Error::None).stale == 1);
    assert(test(Notice, 2, Error::None).notifications == 1);
    for (auto f : {Fragment, Short, Oversize, BadHeader})
        test(f, 1, Error::Malformed);
    test(BadSelf, 0, Error::InvalidId);
    assert(test(Denied, 1, Error::Rejected).rmError == 3);
    assert(test(Collision, 1, Error::InvalidId).submitted == 2);
    auto lost = test(LostRelease, 20, Error::Expired);
    assert(lost.submitted == 3 && lost.outstanding == 17 && lost.cycles == 0);
    for (auto scenario : {ParcelPort::OK, ParcelPort::Refuse, ParcelPort::NoReply, ParcelPort::Unclear,
                          ParcelPort::ReclaimFailure}) {
        Pages mem;
        Metrics m;
        ParcelPort p{scenario};
        Client<ParcelPort> bus(p, m);
        auto ok = bus.probe(prop, 40, 20, mem, true);
        assert(ok == (scenario == ParcelPort::OK));
        if (ok)
            assert(m.cycles == 20 && m.reclaimed == 20 && m.checked == 20 && m.lent == 20 &&
                   !m.outstanding && !m.retained && m.completed == 81);
        else if (scenario == ParcelPort::Refuse)
            assert(!m.retained && !m.outstanding && m.submitted == 4 && m.error == Error::Rejected);
        else
            assert(m.retained == Pages::bytes && m.outstanding == 17 && mem.checks == 0);
    }
    puts("PASS: lend/reclaim wire format, 20 memory cycles, quarantine after ambiguous errors");
    puts("PASS: wire format, 20 leases, malformed replies, mismatches, denial, timeout and cleanup "
         "tracking");
}
