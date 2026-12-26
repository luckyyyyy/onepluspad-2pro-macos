// SPDX-License-Identifier: BSD-2-Clause-Patent
// Compiled alongside the project's BootShim. Send only this boot's RM pair
// and interrupt cells to /chosen; no addresses or IDs are guessed.
#include "ErhaiMemoryFdt.c"
static int capture(const void *fdt, em_u8 *out) {
    struct em_fdt h;
    struct em_fdt_token t;
    if (!em_fdt_open(fdt, EM_MAX_FDT_SIZE, &h))
        return 0;
    const em_u8 *reg = 0, *irq = 0;
    int in_hyp = 0, rm = 0, ok = 0;
    while (em_fdt_next(&h, &t) && t.tag != EM_FDT_END) {
        if (t.depth == 1 && t.tag == EM_FDT_BEGIN)
            in_hyp = em_streq(t.name, "hypervisor");
        if (t.depth != 2 || !in_hyp)
            continue;
        if (t.tag == EM_FDT_BEGIN) {
            rm = 0;
            ok = 1;
            reg = irq = 0;
            continue;
        }
        if (t.tag == EM_FDT_END_NODE) {
            if (!rm || !ok || !reg)
                continue;
            if (!em_be64(reg) || !em_be64(reg + 8) || em_be64(reg) == em_be64(reg + 8))
                return 0;
            for (int i = 0; i < 16; i++)
                out[i] = reg[i];
            for (int i = 0; i < 24; i++)
                out[16 + i] = irq ? irq[i] : 0;
            return 1;
        }
        if (em_streq(t.name, "compatible"))
            rm = em_list_has(t.data, t.len, "gunyah-resource-manager");
        if (em_streq(t.name, "status"))
            ok = em_status_is_okay(t.data, t.len);
        if (em_streq(t.name, "reg") && t.len >= 16)
            reg = t.data;
        if (em_streq(t.name, "interrupts") && t.len == 24)
            irq = t.data;
    }
    return 0;
}
#ifndef TEST_CAPTURE
static void fill_rm(const struct boot_bundle *b, const void *fdt) {
    if (!b || b->tree_bytes < 84 || b->tree_bytes > 1048576 || b->kernel_bytes > 200 * 1024 * 1024)
        return;
    const char name[] = "erhai-gh-rm-diag";
    em_u8 *tree = (em_u8 *)b->data + b->kernel_bytes;
    for (em_u32 i = 0; i + 76 <= b->tree_bytes; i += 4) {
        unsigned j = 0;
        while (j < sizeof(name) && tree[i + j] == name[j])
            j++;
        if (j != sizeof(name) || tree[i + 32] != 40 || tree[i + 33] || tree[i + 34] || tree[i + 35])
            continue;
        for (j = 0; j < 40; j++)
            if (tree[i + 36 + j])
                return;
        capture(fdt, tree + i + 36);
        return;
    }
}
#endif
