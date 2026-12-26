// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <inttypes.h>
// Minimal virtio 1.x split rings over the dedicated Gunyah DMA parcel.
// Queue and MMIO access is serialized by the userspace device mutex.
#pragma once
#include <limits.h>
#define QMAX 128
#define DESC_NEXT 1
#define DESC_WRITE 2
typedef struct {
    U addr;
    uint32_t len;
    uint16_t flags, next;
} Descriptor;
typedef struct {
    uint8_t *p;
    uint32_t len;
    bool write;
} Buffer;
typedef struct {
    U desc, avail, used;
    uint32_t n;
    uint16_t last, head;
    bool enabled;
} Queue;
typedef struct {
    unsigned id, select, features, driverSel, status, irq;
    U negotiated, ops, bytes;
    Queue q[2];
} Device;
static Device devices[3] = {{.id = 2}, {.id = 3}, {.id = 1}};
static uint8_t *disk;
static U diskSize;
static int consoleOn;
static unsigned bellCount;
static const unsigned char mac[6] = {2, 0x45, 0x52, 0x48, 0x41, 2};
static uint8_t *dma(U a, U n) {
    U offset = a - (0x80000000ULL + mem * MB);
    return shared && offset < mapped && n <= mapped - offset ? shared + offset : NULL;
}
static U get(const void *p, unsigned n) {
    U x = 0;
    memcpy(&x, p, n);
    return x;
}
static void put(void *p, U x, unsigned n) { memcpy(p, &x, n); }
static void bad(Device *d, const char *where, U val) {
    fprintf(stderr, "virtio %u %s 0x%" PRIx64 "\n", d->id, where, val);
    atomic_store(&done, 3);
}
static void irq(Device *d) {
    if (d->irq)
        return;
    d->irq = 1;
    U e = 0;
    atomic_thread_fence(memory_order_seq_cst);
    if (call(5, NULL, 0, &e, 1) || e)
        bad(d, "bell", e);
    bellCount++;
}
static int chain(Device *d, Queue *q, Buffer *b, uint16_t *id) {
    if (!q->enabled || !q->n || q->n > QMAX)
        return 0;
    uint8_t *a = dma(q->avail, 6 + q->n * 2);
    uint8_t *t = dma(q->desc, q->n * 16);
    uint8_t *u = dma(q->used, 6 + q->n * 8);
    if (!a || !t || !u) {
        bad(d, "invalid queue", q->desc);
        return -1;
    }
    uint16_t pending = (uint16_t)(get(a + 2, 2) - q->last);
    if (!pending)
        return 0;
    atomic_thread_fence(memory_order_acquire);
    if (pending > q->n) {
        bad(d, "avail", pending);
        return -1;
    }
    *id = get(a + 4 + 2 * (q->last % q->n), 2);
    unsigned idx = *id;
    for (unsigned i = 0; i < q->n; i++) {
        if (idx >= q->n) {
            bad(d, "index", idx);
            return -1;
        }
        Descriptor x;
        memcpy(&x, t + idx * 16, sizeof x);
        uint8_t *p = dma(x.addr, x.len);
        if (!p || x.flags & ~3u) {
            bad(d, "descriptor", x.addr);
            return -1;
        }
        b[i] = (Buffer){p, x.len, !!(x.flags & DESC_WRITE)};
        if (!(x.flags & DESC_NEXT))
            return (int)i + 1;
        idx = x.next;
    }
    bad(d, "descriptor cycle", *id);
    return -1;
}
static void complete(Queue *q, uint16_t id, unsigned len) {
    uint8_t *u = dma(q->used, 6 + q->n * 8);
    uint8_t *e = u + 4 + 8 * (q->head % q->n);
    put(e, id, 4);
    put(e + 4, len, 4);
    q->last++;
    q->head++;
    atomic_thread_fence(memory_order_release);
    put(u + 2, q->head, 2);
}
static unsigned block(Device *d, Buffer *b, int n) {
    if (n < 2 || b[0].write || b[0].len < 16 || !b[n - 1].write || !b[n - 1].len) {
        bad(d, "block layout", n);
        return 0;
    }
    uint32_t type = get(b[0].p, 4);
    U sector = get(b[0].p + 8, 8);
    unsigned len = 0, err = 0;
    if (type == 0 && sector <= diskSize / 512) {
        U off = sector * 512;
        for (int i = 1; i < n - 1; i++) {
            if (!b[i].write || b[i].len > diskSize - off) {
                err = 1;
                break;
            }
            memcpy(b[i].p, disk + off, b[i].len);
            len += b[i].len;
            off += b[i].len;
        }
    } else if (type == 8 && n == 3 && b[1].write) {
        const char id[] = "ErhaiDisk01";
        len = b[1].len < sizeof id ? b[1].len : sizeof id;
        memcpy(b[1].p, id, len);
    } else
        err = 2;
    b[n - 1].p[0] = err;
    d->bytes += len;
    return len + 1;
}
static uint8_t rx[2048];
static unsigned rxlen;
static void transmit(Buffer *b, int n);
static void process(Device *d, unsigned which) {
    if (which > 1 || !(d->status & 4))
        return;
    Queue *q = d->q + which;
    unsigned completed = 0;
    for (unsigned z = 0; z < q->n && !atomic_load(&done); z++) {
        if (which == 0 && ((d->id == 3 && ip == ilen) || (d->id == 1 && !rxlen)))
            break;
        Buffer b[QMAX];
        uint16_t id;
        int n = chain(d, q, b, &id);
        if (n <= 0)
            break;
        unsigned written = 0;
        if (d->id == 2)
            written = block(d, b, n);
        else if (which) {
            if (d->id == 3) {
                consoleOn = 1;
                for (int i = 0; i < n; i++) {
                    if (b[i].write || b[i].len > 65536) {
                        bad(d, "console tx", b[i].len);
                        return;
                    }
                    for (unsigned j = 0; j < b[i].len; j++)
                        putch(b[i].p[j]);
                    d->bytes += b[i].len;
                }
            } else
                transmit(b, n);
        } else {
            for (int i = 0; i < n; i++) {
                if (!b[i].write) {
                    bad(d, "rx read only", b[i].len);
                    return;
                }
                unsigned rem = d->id == 3 ? ilen - ip : rxlen - written;
                unsigned k = b[i].len < rem ? b[i].len : rem;
                if (d->id == 3) {
                    memcpy(b[i].p, input + ip, k);
                    ip += k;
                } else
                    memcpy(b[i].p, rx + written, k);
                written += k;
                if (k == rem)
                    break;
            }
            if (d->id == 1)
                rxlen = 0;
        }
        complete(q, id, written);
        completed++;
        d->ops++;
    }
    if (completed)
        irq(d);
    if (which && d->id != 2)
        process(d, 0);
}
static U accessDevice(unsigned index, unsigned off, bool wr, U val, unsigned w) {
    Device *d = &devices[index];
    unsigned max = d->id == 2 ? 1 : 2;
    Queue *q = d->select < max ? d->q + d->select : NULL;
    U features = (3ULL << 32) | (d->id == 2 ? (1 << 5) | (1 << 2) : d->id == 1 ? (1 << 5) : 0);
    if (d->id == 2 && !disk)
        return 0;
    if (wr) {
        uint32_t v = (uint32_t)val;
        switch (off) {
        case 0x14:
            d->features = v;
            break;
        case 0x20:
            if (d->driverSel < 2) {
                unsigned s = 32 * d->driverSel;
                d->negotiated = (d->negotiated & ~(0xffffffffULL << s)) | ((U)v << s);
            }
            break;
        case 0x24:
            d->driverSel = v;
            break;
        case 0x30:
            d->select = v;
            break;
        case 0x38:
            if (q && v && !(v & (v - 1)) && v <= QMAX)
                q->n = v;
            break;
        case 0x44:
            if (q)
                q->enabled = !!v;
            break;
        case 0x50:
            if (v < max)
                process(d, v);
            break;
        case 0x64:
            d->irq &= ~v;
            break;
        case 0x70:
            if (!v) {
                unsigned id = d->id;
                U ops = d->ops, bytes = d->bytes;
                *d = (Device){.id = id, .ops = ops, .bytes = bytes};
                break;
            }
            d->status = v;
            if ((v & 8) && (d->negotiated & features & (3ULL << 32)) != (3ULL << 32))
                d->status &= ~8u;
            break;
        case 0x80:
        case 0x84:
        case 0x90:
        case 0x94:
        case 0xa0:
        case 0xa4:
            if (q) {
                U *a = off < 0x90 ? &q->desc : off < 0xa0 ? &q->avail : &q->used;
                *a = off & 4 ? (*a & 0xffffffff) | ((U)v << 32) : (*a & ~0xffffffffULL) | v;
            }
            break;
        }
        return 0;
    }
    switch (off) {
    case 0:
        return 0x74726976;
    case 4:
        return 2;
    case 8:
        return d->id;
    case 12:
        return 0x45524841;
    case 0x10:
        return d->features < 2 ? (uint32_t)(features >> (d->features * 32)) : 0;
    case 0x34:
        return q ? QMAX : 0;
    case 0x44:
        return q && q->enabled;
    case 0x60:
        return d->irq;
    case 0x70:
        return d->status;
    }
    if (off >= 0x100 && off < 0x140 && w && w <= 8) {
        uint8_t cfg[72] = {};
        if (d->id == 2) {
            put(cfg, diskSize / 512, 8);
            put(cfg + 12, QMAX - 2, 4);
        }
        if (d->id == 1)
            memcpy(cfg, mac, 6);
        return get(cfg + off - 0x100, w);
    }
    return 0;
}
