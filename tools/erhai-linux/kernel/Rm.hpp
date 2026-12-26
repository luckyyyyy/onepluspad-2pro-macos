// SPDX-License-Identifier: BSD-2-Clause-Patent
// SM8750, little-endian ARM64. Wire format from linux-sm8750 e870203,
// drivers/virt/gunyah/{rsc_mgr,rsc_mgr_rpc}.c. Single owner, one RPC in flight.
#pragma once
#include <stdint.h>
namespace erhai {
using Word = uint64_t;
struct Exit {
    Word state = 0, address = 0, width = 0, data = 0;
};
struct Result {
    Word code, value;
};
enum class Stage : uint32_t {
    Identify,
    Transport,
    Self,
    Allocate,
    Release,
    Ready,
    Lend,
    Reclaim,
    Memory,
    Configure,
    Init,
    Resources,
    Start,
    Execute,
    Stop,
    Reset
};
enum class Error : uint32_t {
    None,
    Api,
    Handoff,
    Tx,
    Rx,
    Expired,
    Malformed,
    Rejected,
    InvalidId,
    Allocation,
    Verify,
    Guest,
    NoVcpu
};
struct Metrics {
    Word runNs = 0, exitState = 0, exitAddress = 0, exitWidth = 0, exitData = 0;
    uint32_t runs = 0, matched = 0, resourceCount = 0, vmStatus = 0, failingOp = 0, stopped = 0, resets = 0;
    Word api = 0, features = 0, elapsedNs = 0, lastNs = 0, worstNs = 0, hyperError = 0;
    uint32_t rmError = 0, submitted = 0, completed = 0, polled = 0, empty = 0, notifications = 0, stale = 0;
    uint32_t lent = 0, reclaimed = 0, retained = 0, checked = 0;
    uint32_t cycles = 0, host = 0, outstanding = 0, txSpi = 0, rxSpi = 0;
    Stage stage = Stage::Identify;
    Error error = Error::None;
    // A lost LEND reply leaves no handle. Only the initial host-owned
    // allocation stage permits image loading, even if the handle is zero.
    bool imageWritable(bool uncertain) const {
        return !uncertain && stage == Stage::Memory && !outstanding && error == Error::None;
    }
};
struct Queues {
    Word tx = 0, rx = 0;
    static Word read(const uint8_t *p, unsigned n) {
        Word v = 0;
        while (n--)
            v = (v << 8) | *p++;
        return v;
    }
    bool decode(const uint8_t *p, unsigned size, Metrics &m) {
        if (!p || size != 40)
            return false;
        tx = read(p, 8);
        rx = read(p + 8, 8);
        m.txSpi = uint32_t(read(p + 20, 4));
        m.rxSpi = uint32_t(read(p + 32, 4));
        return tx && rx && tx != rx && tx != ~Word(0) && rx != ~Word(0);
    }
};
// Private transactions, defined by the RM protocol. No user-controlled RPCs.
constexpr uint32_t configure = 0x56000009, initialize = 0x5600000b, resources = 0x56000020,
                   launch = 0x56000004, stopVM = 0x56000005, resetVM = 0x56000006;
constexpr uint32_t getSelf = 0x56000024, allocate = 0x56000001, release = 0x56000002;
constexpr uint32_t lend = 0x51000012, reclaim = 0x51000015;
constexpr uint32_t maxCycles = 20;
constexpr Word emptyQueue = 60;
constexpr Word runDeadlineNs = 20000000;
// Boot-time scheduling can delay replies. Back off without replaying the request.
constexpr Word replyDeadlineNs = 5000000000ULL;
constexpr uint32_t share = 0x51000013, append = 0x51000018;
struct Range {
    Word base, bytes;
};
struct Live;
template <class Port> class Client {
    friend struct Live;
    Word vcpus[4]{}, bell = 0;
    uint32_t cores = 0, dtOffset = 0x100000;
    Port &port;
    Metrics &m;
    Queues q{};
    uint16_t seq = 0;
    Word cpu = 0;
    bool execute = false;
    alignas(256) uint32_t rx[60]{};
    alignas(256) uint32_t tx[60]{};
    bool fail(Error e) {
        m.error = e;
        return false;
    }
    void notification(Word n) {
        ++m.notifications;
        if (n < 12 || !m.outstanding || (rx[2] & 0xffff) != m.outstanding)
            return;
        if (rx[1] == 0x56100001)
            m.vmStatus = 9;
        if (rx[1] == 0x56100008 && n >= 16)
            m.vmStatus = rx[3] & 255;
    }
    bool waitStatus(uint32_t desired) {
        auto begin = port.now();
        for (unsigned i = 0; i < 8192 && port.ns(port.now() - begin) < replyDeadlineNs; i++) {
            if (m.vmStatus == desired)
                return true;
            auto r = port.recv(q.rx, rx, sizeof(rx));
            ++m.polled;
            if (r.code == emptyQueue) {
                ++m.empty;
                port.pause(i);
                continue;
            }
            if (r.code) {
                m.hyperError = r.code;
                return fail(Error::Rx);
            }
            if (r.value < 8 || r.value > sizeof(rx))
                return fail(Error::Malformed);
            if ((rx[0] & 0xffff) == 0x0321)
                notification(r.value);
            else
                ++m.stale;
        }
        return fail(Error::Expired);
    }
    bool call(uint32_t op, uint32_t &id, Word pa = 0, uint32_t bytes = 0, const Range *ranges = nullptr,
              unsigned count = 0, bool more = false) {
        const uint32_t stamp = uint32_t(++seq) << 16;
        tx[0] = stamp | 0x0121;
        tx[1] = op;
        tx[2] = op == allocate || op == lend ? 0 : id;
        unsigned length = op == getSelf ? 8 : 12;
        if (ranges && (op == lend || op == append || op == share)) {
            if (!count || count > 12)
                return fail(Error::Malformed);
            unsigned k = 2;
            if (op == append) {
                tx[k++] = id;
                tx[k++] = more ? 0 : 1;
            } else {
                tx[k++] = more ? 2u << 16 : 0;
                tx[k++] = op == share ? 0x53484d31 : 0;
                tx[k++] = op == share ? 2 : 1;
                tx[k++] = m.outstanding | ((op == share ? 6u : 7u) << 16);
                if (op == share)
                    tx[k++] = m.host | (6u << 16);
            }
            tx[k++] = count;
            for (unsigned j = 0; j < count; j++) {
                auto &a = ranges[j];
                tx[k++] = uint32_t(a.base);
                tx[k++] = uint32_t(a.base >> 32);
                tx[k++] = uint32_t(a.bytes);
                tx[k++] = uint32_t(a.bytes >> 32);
            }
            if (op != append)
                tx[k++] = 0;
            length = 4 * k;
        } else if (op == lend) {
            // Normal memory, label zero. One guest RW ACL, one contiguous
            // physical region. Only the built-in ARM64 guest requests execute.
            tx[3] = 0;
            tx[4] = 1;
            tx[5] = ((execute ? 7U : 6U) << 16) | m.outstanding;
            tx[6] = 1;
            tx[7] = uint32_t(pa);
            tx[8] = uint32_t(pa >> 32);
            tx[9] = bytes;
            tx[10] = 0;
            tx[11] = 0;
            length = 48;
        } else if (op == reclaim) {
            tx[2] = id;
            tx[3] = 0;
            length = 16;
        }
        if (op == configure) {
            tx[2] = m.outstanding;
            tx[3] = id;
            tx[4] = tx[5] = tx[6] = tx[7] = tx[9] = tx[11] = 0;
            tx[8] = dtOffset;
            tx[10] = 0x10000;
            length = 48;
        } else if (op == stopVM) {
            tx[2] = id | (1U << 16);
            tx[3] = 3;
            length = 16;
        }
        Word start = port.now();
        auto s = port.send(q.tx, tx, length);
        if (s.code) {
            m.hyperError = s.code;
            return fail(Error::Tx);
        }
        ++m.submitted;
        // Timeout is terminal. Repeating a request could allocate a second VMID.
        for (unsigned i = 0; i < 8192; i++) {
            if (port.ns(port.now() - start) >= replyDeadlineNs)
                break;
            auto r = port.recv(q.rx, rx, sizeof(rx));
            ++m.polled;
            if (r.code == emptyQueue) {
                ++m.empty;
                port.pause(i);
                continue;
            }
            if (r.code) {
                m.hyperError = r.code;
                return fail(Error::Rx);
            }
            if (r.value < 8 || r.value > sizeof(rx) || (rx[0] & 255) != 0x21)
                return fail(Error::Malformed);
            if (((rx[0] >> 8) & 3) == 3) {
                notification(r.value);
                continue;
            }
            if ((rx[0] & 0xffff0000) != stamp || rx[1] != op) {
                ++m.stale;
                continue;
            }
            if ((rx[0] & 0xffff) != 0x0221 || r.value < 12)
                return fail(Error::Malformed);
            m.lastNs = port.ns(port.now() - start);
            if (m.lastNs > m.worstNs)
                m.worstNs = m.lastNs;
            if (rx[2]) {
                m.rmError = rx[2];
                m.failingOp = op;
                return fail(Error::Rejected);
            }
            if (op == resources) {
                if (r.value < 16 || rx[3] > 5 || r.value != 16 + rx[3] * 44)
                    return fail(Error::Malformed);
                m.resourceCount = rx[3];
                cpu = bell = cores = 0;
                for (unsigned j = 0; j < rx[3]; ++j) {
                    auto e = rx + 4 + j * 11;
                    Word cap = e[3] | Word(e[4]) << 32;
                    if (cap && cap != ~Word(0)) {
                        if ((e[0] & 255) == 4 && cores < 4)
                            vcpus[cores++] = cap;
                        if ((e[0] & 255) == 0)
                            bell = cap;
                    }
                    cpu = vcpus[0];
                }
                ++m.completed;
                return cpu && cpu != ~Word(0) ? true : fail(Error::NoVcpu);
            }
            bool noPayload = op != getSelf && op != allocate && op != lend && op != share;
            if (r.value != (noPayload ? 12u : 16u))
                return fail(Error::Malformed);
            if (op == lend || op == share) {
                if (rx[3] == 0xffffffffU)
                    return fail(Error::InvalidId);
                id = rx[3];
            } else if (!noPayload) {
                id = rx[3] & 0xffff;
                if (!id || id == 0xffff || (op == allocate && id == m.host))
                    return fail(Error::InvalidId);
            }
            ++m.completed;
            return true;
        }
        m.failingOp = op;
        return fail(Error::Expired);
    }

    // Proxy scheduling: execute only the built-in arithmetic test.
    // A stop and reset must be acknowledged before a page is touched again.
    bool guestCycle(uint32_t guest, uint32_t handle, uint32_t limit) {
        m.vmStatus = 0;
        m.stage = Stage::Configure;
        if (!call(configure, handle))
            return false;
        m.stage = Stage::Init;
        if (!call(initialize, guest))
            return false;
        m.stage = Stage::Resources;
        if (!call(resources, guest))
            return false;
        m.stage = Stage::Start;
        if (!call(launch, guest))
            return false;
        m.stage = Stage::Execute;
        auto begin = port.now();
        Exit out{};
        bool passed = false;
        for (unsigned i = 0; i < 128 && port.ns(port.now() - begin) < runDeadlineNs; i++) {
            auto code = port.run(cpu, out);
            ++m.runs;
            if (code == ~Word(1))
                continue;
            if (code) {
                m.hyperError = code;
                break;
            }
            m.exitState = out.state;
            m.exitAddress = out.address;
            m.exitWidth = out.width;
            m.exitData = out.data;
            if (out.state == 0 || out.state == 3)
                continue;
            passed = out.state == 5 && out.address == 0x09000000 && out.width == 4 &&
                     uint32_t(out.data) == limit * (limit + 1) / 2;
            break;
        }
        m.runNs += port.ns(port.now() - begin);
        if (passed)
            ++m.matched;
        m.stage = Stage::Stop;
        if (!call(stopVM, guest) || !waitStatus(9))
            return false;
        ++m.stopped;
        m.stage = Stage::Reset;
        if (!call(resetVM, guest) || !waitStatus(11))
            return false;
        ++m.resets;
        return true;
    }

  public:
    Client(Port &p, Metrics &stats) : port(p), m(stats) {}
    template <class Memory>
    bool probe(const uint8_t *property, unsigned length, unsigned cycles, Memory &mem, bool testMemory,
               bool runGuest = false) {
        execute = runGuest;
        if (execute && !testMemory)
            return fail(Error::Handoff);
        auto id = port.identify();
        m.api = id.code;
        m.features = id.value;
        if ((m.api & 0xffff) != 0x8001)
            return fail(Error::Api);
        m.stage = Stage::Transport;
        if (!q.decode(property, length, m) || cycles > maxCycles)
            return fail(Error::Handoff);
        m.stage = Stage::Self;
        if (!call(getSelf, m.host))
            return false;
        Word pa = 0;
        if (testMemory) {
            m.stage = Stage::Memory;
            pa = mem.acquire();
            if (!pa || (pa & 4095) || pa > ((1ULL << 36) - Memory::bytes))
                return fail(Error::Allocation);
        }
        for (unsigned i = 0; i < cycles; i++) {
            m.stage = Stage::Allocate;
            uint32_t guest = 0;
            if (!call(allocate, guest))
                return false;
            m.outstanding = guest;
            if (testMemory) {
                uint32_t handle = 0;
                if (execute)
                    mem.populate(100 + i);
                m.stage = Stage::Lend;
                m.retained = Memory::bytes;
                if (!call(lend, handle, pa, Memory::bytes)) {
                    // Definitively rejected or never sent. A lost response
                    // instead quarantines this allocation until reboot.
                    if (m.error == Error::Rejected || m.error == Error::Tx) {
                        m.retained = 0;
                        if (call(release, guest))
                            m.outstanding = 0;
                    }
                    return false;
                }
                ++m.lent;
                if (execute && !guestCycle(guest, handle, 100 + i))
                    return false;
                m.stage = Stage::Reclaim;
                if (!call(reclaim, handle))
                    return false;
                ++m.reclaimed;
                m.retained = 0;
            }
            m.stage = Stage::Release;
            if (!call(release, guest))
                return false;
            m.outstanding = 0;
            if (testMemory) {
                m.stage = Stage::Memory;
                if (!mem.check())
                    return fail(Error::Verify);
                ++m.checked;
            }
            if (execute && m.matched != i + 1)
                return fail(Error::Guest);
            ++m.cycles;
        }
        m.stage = Stage::Ready;
        return true;
    }
};
} // namespace erhai
