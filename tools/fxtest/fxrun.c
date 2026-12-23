// Runs an .fxb through the firmware FX VM (src/DALHAL/FX/fxvm.c) and prints the CRC-32 of every frame, so
// tools/fxtest/fxtest.js can compare the JS VM of the FX extension with it bit for bit.
//
//   gcc -O2 -I../../src/DALHAL/FX -o fxrun fxrun.c ../../src/DALHAL/FX/fxvm.c
//   fxrun <file.fxb> <N> <NC> <frames> <dt ms> [param index=value ...]
//
// Output: "load <err> <record>" or "ok <name> <alloc>", then "<frame> <crc32>" per frame. Frame k is rendered with
// T = k * dt and DT = dt (DT = 0 for the first), with the previous frame as prev (as the RP2040 render loop).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fxvm.h"

int main(int argc, char** argv) {
    if (argc < 6) { fprintf(stderr, "usage: fxrun <file.fxb> <N> <NC> <frames> <dt ms> [index=value ...]\n"); return 2; }
    FILE* f = fopen(argv[1], "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", argv[1]); return 2; }
    static uint8_t buf[65536];
    size_t n = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    int32_t N = atoi(argv[2]), NC = atoi(argv[3]), frames = atoi(argv[4]), dt = atoi(argv[5]);

    fxvm_loader_t L;
    fxvm_loader_begin(&L, N, NC, 48 * 1024);
    for (size_t k = 0; k < n; k += 7) fxvm_loader_feed(&L, buf + k, (uint32_t)(n - k < 7 ? n - k : 7));   // small pieces, as from a file
    fxvm_prog_t* p = fxvm_loader_end(&L);
    if (!p) { printf("load %u %u\n", L.err, L.errRecord); return 1; }
    printf("ok %s %u\n", p->name, p->allocSize);
    for (int a = 6; a < argc; a++) {
        unsigned idx; int val;
        if (sscanf(argv[a], "%u=%d", &idx, &val) == 2) fxvm_param_set(p, idx, val);
    }
    size_t bytes = (size_t)N * (size_t)NC * 3;
    uint8_t* rgb[2] = { calloc(1, bytes), calloc(1, bytes) };
    int cur = 0;
    for (int32_t k = 0; k < frames; k++) {
        fxvm_render(p, N, NC, k * dt, k ? dt : 0, rgb[cur ^ 1], rgb[cur]);
        printf("%d %08X\n", (int)k, (unsigned)fxvm_crc32(0, rgb[cur], (uint32_t)bytes));
        cur ^= 1;
    }
    fxvm_free(p);
    return 0;
}
