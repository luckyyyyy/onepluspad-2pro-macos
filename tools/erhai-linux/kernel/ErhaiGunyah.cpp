// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <IOKit/IOService.h>
#include <kern/thread.h>
#include "Hvc.hpp"
#include "Parcel.hpp"
#include "Control.hpp"
extern "C" int SecureDTLookupEntry(const void *, const char *, const void **);
extern "C" int SecureDTGetProperty(const void *, const char *, const void **, unsigned *);
extern "C" int PE_parse_boot_argn(const char *, void *, int);
class ErhaiGunyah final : public IOService {
    OSDeclareDefaultStructors(ErhaiGunyah);

    void measure(unsigned mode);
    static void worker(void *context, wait_result_t) {
        auto self = static_cast<ErhaiGunyah *>(context);
        // Separate the repeated VM test from driver matching and early boot.
        IOSleep(75000);
        if (!self->isInactive())
            self->measure(5);
        self->release();
    }

  public:
    bool start(IOService *provider) override;
    IOReturn newUserClient(task_t t, void *s, UInt32 type, OSDictionary *props,
                           IOUserClient **out) override {
        if (!out || !t || type != 0 || !erhai::live.lock)
            return kIOReturnUnsupported;
        *out = nullptr;
        if (IOUserClient::clientHasPrivilege(s, kIOClientPrivilegeAdministrator) != kIOReturnSuccess)
            return kIOReturnNotPrivileged;
        auto c = new ErhaiVMClient;
        if (!c)
            return kIOReturnNoMemory;
        if (!c->initWithTask(t, s, type, props) || !c->attach(this)) {
            c->release();
            return kIOReturnError;
        }
        if (!c->start(this)) {
            c->detach(this);
            c->release();
            return kIOReturnError;
        }
        *out = c;
        return kIOReturnSuccess;
    }
    IOReturn newUserClient(task_t t, void *s, UInt32 type, IOUserClient **out) override {
        return newUserClient(t, s, type, nullptr, out);
    }
};
OSDefineMetaClassAndStructors(ErhaiGunyah, IOService);
bool ErhaiGunyah::start(IOService *provider) {
    unsigned mode = 0;
    if (!PE_parse_boot_argn("erhai-gh", &mode, sizeof(mode)) || (mode < 1 || mode > 6))
        return false;
    if (!IOService::start(provider))
        return false;
    if (mode == 6) {
        const void *node = nullptr, *prop = nullptr;
        unsigned len = 0;
        SecureDTLookupEntry(nullptr, "/chosen", &node);
        if (node)
            SecureDTGetProperty(node, "erhai-gh-rm-diag", &prop, &len);
        if (!prop || len != 40 || erhai::live.lock)
            return false;
        memcpy(erhai::live.desc, prop, len);
        erhai::live.lock = IOLockAlloc();
        if (!erhai::live.lock)
            return false;
        setProperty("Mode", 6, 32);
        registerService();
        IOLog("GH500: mode=6 VMM ready\n");
        return true;
    }
    if (mode == 5) {
        thread_t thread = nullptr;
        retain();
        if (kernel_thread_start(worker, this, &thread) != KERN_SUCCESS) {
            release();
            IOLog("GH500: err=worker-start\n");
            IOService::stop(provider);
            return false;
        }
        thread_deallocate(thread);
    } else {
        measure(mode);
    }
    return true;
}
void ErhaiGunyah::measure(unsigned mode) {
    const void *node = nullptr, *prop = nullptr;
    unsigned len = 0;
    SecureDTLookupEntry(nullptr, "/chosen", &node);
    if (node)
        SecureDTGetProperty(node, "erhai-gh-rm-diag", &prop, &len);
    erhai::Hvc h;
    erhai::Metrics m{};
    erhai::Client<erhai::Hvc> client(h, m);
    erhai::Parcel mem;
    auto start = h.now();
    bool ok = client.probe(static_cast<const uint8_t *>(prop), len,
                           mode == 4   ? 1
                           : mode >= 2 ? erhai::maxCycles
                                       : 0,
                           mem, mode >= 3, mode >= 4);
    if (!m.retained)
        mem.close();
    m.elapsedNs = h.ns(h.now() - start);
    setProperty("ProbePassed", ok);
    setProperty("Mode", mode, 32);
#define REPORT(x) setProperty(#x, static_cast<unsigned long long>(m.x), 64)
    REPORT(runs);
    REPORT(matched);
    REPORT(resourceCount);
    REPORT(vmStatus);
    REPORT(failingOp);
    REPORT(stopped);
    REPORT(resets);
    REPORT(runNs);
    REPORT(exitState);
    REPORT(exitAddress);
    REPORT(exitWidth);
    REPORT(exitData);
    REPORT(lent);
    REPORT(reclaimed);
    REPORT(retained);
    REPORT(checked);
    REPORT(stage);
    REPORT(error);
    REPORT(api);
    REPORT(features);
    REPORT(host);
    REPORT(txSpi);
    REPORT(rxSpi);
    REPORT(hyperError);
    REPORT(rmError);
    REPORT(elapsedNs);
    REPORT(lastNs);
    REPORT(worstNs);
    REPORT(submitted);
    REPORT(completed);
    REPORT(polled);
    REPORT(empty);
    REPORT(stale);
    REPORT(notifications);
    REPORT(cycles);
    REPORT(outstanding);
#undef REPORT
    IOLog("GH500: matched=%u exit=%llu data=%llu vmStatus=%u rmErr=%u outstanding=%u retained=%u\n",
          m.matched, m.exitState, m.exitData, m.vmStatus, m.rmError, m.outstanding, m.retained);
    IOLog("GH500: mode=%u stage=%u error=%u host=%u cycles=%u calls=%u\n", mode, unsigned(m.stage),
          unsigned(m.error), m.host, m.cycles, m.completed);
    registerService();
}
extern "C" int native_kext_start(void *, void *) { return 0; }
extern "C" int native_kext_stop(void *, void *) { return 0; }
