// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <assert.h>
typedef uint64_t U;
#define MB (1ull << 20)
static int mem = 2048;
static U mapped = 4 * MB;
static uint8_t *shared;
static unsigned ip, ilen;
static char input[16] = "echo";
static atomic_int done;
static int call(unsigned sel, const U *in, unsigned n, U *out, unsigned count) {
    assert(sel == 5 && !in && !n && count == 1);
    *out = 0;
    return 0;
}
static void putch(unsigned char c) { (void)c; }
#include "../user/virtio.h"
static void transmit(Buffer *b, int n) {
    (void)b;
    (void)n;
}
int main(void) {
    shared = calloc(1, mapped);
    disk = calloc(1, 4096);
    diskSize = 4096;
    U base = 0x100000000ULL;
    assert(!dma(base - 1, 1) && !dma(base + mapped, 1) && !dma(base + 2, ~0ULL));
    assert(dma(base + mapped - 1, 1));
    assert(accessDevice(0, 0, false, 0, 4) == 0x74726976);
    Device *d = &devices[0];
    d->status = 4;
    Queue *q = d->q;
    *q = (Queue){base, base + 4096, base + 8192, 8, 0, 0, true};
    Descriptor *t = (Descriptor *)shared;
    t[0] = (Descriptor){base + 12288, 16, 1, 1};
    t[1] = (Descriptor){base + 16384, 512, 3, 2};
    t[2] = (Descriptor){base + 20480, 1, 2, 0};
    put(shared + 4098, 1, 2);
    disk[3] = 77;
    process(d, 0);
    assert(q->last == 1 && bellCount == 1 && d->bytes == 512 && shared[16387] == 77);
    assert(get(shared + 8194, 2) == 1 && get(shared + 8200, 4) == 513);
    // Test hostile inputs against a synthetic byte array.
    put(shared + 4098, 2, 2);
    t[1].next = 1;
    process(d, 0);
    assert(done == 3 && q->last == 1);
    done = 0;
    t[1].next = 2;
    t[2].addr = base + mapped;
    process(d, 0);
    assert(done == 3 && q->last == 1);
    done = 0;
    t[2].addr = base + 20480;
    put(shared + 12296, ~0ULL, 8);
    process(d, 0);
    assert(shared[20480] == 2 && d->bytes == 512);
    free(disk);
    free(shared);
    puts("PASS: virtio split ring, 64-bit DMA, read, malformed chain and invalid sector");
}
