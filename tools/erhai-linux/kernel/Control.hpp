// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include "Live.hpp"
class ErhaiVMClient final : public IOUserClient {
    OSDeclareDefaultStructors(ErhaiVMClient);
    bool closed = false;
    struct Guard {
        Guard() { IOLockLock(erhai::live.lock); }
        ~Guard() { IOLockUnlock(erhai::live.lock); }
    };
    static void report(bool ok) {
        auto &v = erhai::live;
        auto &s = v.stats;
        IOLog("GH500: vm clean=%u opens=%u drops=%u stage=%u rm=%u err=%u id=%u quarantined=%u\n", ok,
              v.openCount, v.cleanCount, unsigned(s.stage), s.rmError, unsigned(s.error), s.outstanding,
              v.uncertain);
    }
    void finish() {
        auto &v = erhai::live;
        Guard g;
        closed = true;
        if (v.owner != this)
            return;
        while (v.active)
            IOLockSleep(v.lock, &v.active, THREAD_UNINT);
        bool ok = v.teardown();
        if (!ok)
            v.uncertain = true;
        report(ok);
        if (auto provider = getProvider()) {
            provider->setProperty("VMOpens", v.openCount, 32);
            provider->setProperty("VMCleanups", v.cleanCount, 32);
            provider->setProperty("VMQuarantined", v.uncertain);
            provider->setProperty("VMOutstanding", v.stats.outstanding, 32);
        }
        v.owner = nullptr;
    }

  public:
    IOReturn clientClose() override {
        finish();
        terminate();
        return kIOReturnSuccess;
    }
    void stop(IOService *p) override {
        finish();
        IOUserClient::stop(p);
    }
    IOReturn clientMemoryForType(UInt32 type, IOOptionBits *options, IOMemoryDescriptor **out) override {
        auto &v = erhai::live;
        Guard g;
        if (type != 1 || !out || closed || v.owner != this || !v.started || !v.dma.buf || !v.handed[1])
            return kIOReturnNotReady;
        v.dma.buf->retain();
        *out = v.dma.buf;
        if (options)
            *options = 0;
        return kIOReturnSuccess;
    }
    IOReturn externalMethod(uint32_t sel, IOExternalMethodArguments *a, IOExternalMethodDispatch *,
                            OSObject *, void *) override {
        using namespace erhai;
        auto &v = live;
        if (!a || a->structureInputSize || a->structureInputDescriptor || a->structureOutputDescriptor ||
            a->structureOutputSize)
            return kIOReturnBadArgument;
        constexpr unsigned nin[] = {2, 3, 0, 2, 0, 0, 0};
        constexpr unsigned nout[] = {2, 0, 8, 5, 8, 1, 4};
        if (sel >= 7 || a->scalarInputCount != nin[sel] || a->scalarOutputCount < nout[sel])
            return kIOReturnBadArgument;
        a->scalarOutputCount = nout[sel];
        auto in = a->scalarInput;
        auto out = a->scalarOutput;
        Guard guard;
        if (closed)
            return kIOReturnNotOpen;
        if (sel == 6) {
            out[0] = v.openCount;
            out[1] = v.cleanCount;
            out[2] = v.uncertain;
            out[3] = v.stats.outstanding;
            return kIOReturnSuccess;
        }
        if (sel == 0) {
            if (v.uncertain || v.owner)
                return kIOReturnBusy;
            if (in[0] > 2048 || in[1] > 8)
                return kIOReturnBadArgument;
            if (!v.reserve(unsigned(in[0]), unsigned(in[1]))) {
                if (auto p = getProvider()) {
                    p->setProperty("AllocFailure", v.failCode, 32);
                    p->setProperty("AllocRemain", v.remain, 32);
                    p->setProperty("AllocBlock", v.lastBlock, 32);
                    p->setProperty("VMAlternateMiB", v.alt, 32);
                    p->setProperty("FailedSpans", v.count, 32);
                    p->setProperty("FailedRanges", v.nsg, 32);
                }
                v.teardown();
                return kIOReturnNoMemory;
            }
            v.owner = this;
            if (auto p = getProvider()) {
                p->setProperty("VMAlternateMiB", v.alt, 32);
                p->setProperty("VMExtraMiB", v.extra, 32);
            }
            out[0] = v.count;
            out[1] = v.nsg;
            return kIOReturnSuccess;
        }
        if (v.owner != this)
            return kIOReturnNotOpen;
        if (sel == 1)
            return v.load(in[0], in[1], in[2]) ? kIOReturnSuccess : kIOReturnBadArgument;
        if (sel == 2 || sel == 4) {
            if (v.active || (sel == 2 && (v.started || v.stats.outstanding)))
                return kIOReturnBusy;
            bool ok = sel == 2 ? v.boot() : v.teardown();
            auto &s = v.stats;
            out[0] = ok;
            out[1] = unsigned(s.stage);
            out[2] = unsigned(s.error);
            out[3] = s.rmError;
            out[4] = s.failingOp;
            out[5] = v.cores;
            out[6] = !!v.bell;
            out[7] = s.completed;
            if (sel == 4) {
                if (ok)
                    v.owner = nullptr;
                report(ok);
                if (auto p = getProvider()) {
                    p->setProperty("VMOpens", v.openCount, 32);
                    p->setProperty("VMCleanups", v.cleanCount, 32);
                    p->setProperty("VMQuarantined", !ok);
                    p->setProperty("VMOutstanding", s.outstanding, 32);
                }
            }
            return kIOReturnSuccess;
        }
        if (!v.started || v.uncertain)
            return kIOReturnNotReady;
        if (sel == 5) {
            if (!v.bell)
                return kIOReturnUnsupported;
            out[0] = Hvc::invoke(0xc6008012, v.bell, 1).code;
            return kIOReturnSuccess;
        }
        if (in[0] >= v.cores)
            return kIOReturnBadArgument;
        unsigned bit = 1u << in[0];
        if (v.active & bit)
            return kIOReturnBusy;
        v.active |= bit;
        Word cap = v.caps[in[0]], resume = in[1];
        IOLockUnlock(v.lock);
        Exit ex{};
        Word code = 0;
        // Avoid a roundtrip for retries and preemption. Return periodically
        // to let the VMM notice signals and service its peripheral queues.
        Word begin = v.hyp.now();
        for (unsigned i = 0; i < 64; i++) {
            code = Hvc::invoke(0xc6008065, cap, resume, 0, 0, &ex).code;
            if (code != ~Word(1)) {
                resume = 0;
                if (code || ex.state)
                    break;
            }
            if (v.hyp.ns(v.hyp.now() - begin) >= 2000000)
                break;
        }
        out[0] = code;
        out[1] = ex.state;
        out[2] = ex.address;
        out[3] = ex.width;
        out[4] = ex.data;
        IOLockLock(v.lock);
        v.active &= ~bit;
        if (!v.active)
            IOLockWakeup(v.lock, &v.active, false);
        return kIOReturnSuccess;
    }
};
OSDefineMetaClassAndStructors(ErhaiVMClient, IOUserClient);
