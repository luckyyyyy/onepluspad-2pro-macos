// SPDX-License-Identifier: BSD-2-Clause-Patent
#define TEST_CAPTURE
#include "../boot/handoff.c"
#include <stdio.h>
#include <assert.h>
static unsigned char blob[EM_MAX_FDT_SIZE];
int main(int argc, char **argv) {
    assert(argc == 3);
    for (int i = 1; i < 3; i++) {
        FILE *in = fopen(argv[i], "rb");
        assert(in);
        size_t n = fread(blob, 1, sizeof(blob), in);
        fclose(in);
        assert(n >= 40 && em_be32(blob + 4) <= n);
        unsigned char out[40] = {0};
        assert(capture(blob, out) == (i == 1));
        if (i == 1) {
            assert(em_be64(out) != em_be64(out + 8));
            assert(em_be32(out + 20) == 960 && em_be32(out + 32) == 961);
        }
        blob[0] = 0;
        assert(!capture(blob, out));
    }
    puts("PASS: sanitized live tree, static board tree and corrupt FDT");
}
