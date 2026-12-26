// SPDX-License-Identifier: BSD-2-Clause-Patent
// Read only aggregate counters. No client access to RM capability IDs.
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <stdio.h>
#include <string.h>
static int read_num(CFDictionaryRef props, const char *key, long long *out) {
    CFStringRef s = CFStringCreateWithCString(NULL, key, kCFStringEncodingASCII);
    CFTypeRef value = CFDictionaryGetValue(props, s);
    CFRelease(s);
    return value && CFGetTypeID(value) == CFNumberGetTypeID() &&
           CFNumberGetValue(value, kCFNumberLongLongType, out);
}
int main(void) {
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("ErhaiGunyah"));
    if (!svc) {
        fprintf(stderr, "ErhaiGunyah service not registered\n");
        return 2;
    }
    CFMutableDictionaryRef props = NULL;
    kern_return_t rc = IORegistryEntryCreateCFProperties(svc, &props, NULL, 0);
    IOObjectRelease(svc);
    if (rc || !props) {
        fprintf(stderr, "IORegistry error: 0x%x\n", rc);
        return 3;
    }
    const char *keys[] = {
        "Mode",      "api",        "features", "stage",     "error",     "host",      "txSpi",
        "rxSpi",     "hyperError", "rmError",  "submitted", "completed", "cycles",    "outstanding",
        "elapsedNs", "lastNs",     "worstNs",  "polled",    "empty",     "stale",     "notifications",
        "lent",      "reclaimed",  "retained", "checked",   "runs",      "matched",   "resourceCount",
        "vmStatus",  "failingOp",  "stopped",  "resets",    "runNs",     "exitState", "exitAddress",
        "exitWidth", "exitData"};
    const int passed = CFDictionaryGetValue(props, CFSTR("ProbePassed")) == kCFBooleanTrue;
    printf("{\"passed\":%s", passed ? "true" : "false");
    int missing = 0;
    for (unsigned i = 0; i < sizeof(keys) / sizeof(*keys); i++) {
        long long v;
        if (!read_num(props, keys[i], &v)) {
            missing = 1;
            continue;
        }
        if (!strcmp(keys[i], "api") || !strcmp(keys[i], "features"))
            printf(",\"%s\":\"0x%llx\"", keys[i], (unsigned long long)v);
        else
            printf(",\"%s\":%lld", keys[i], v);
    }
    puts("}");
    CFRelease(props);
    return missing ? 4 : !passed;
}
