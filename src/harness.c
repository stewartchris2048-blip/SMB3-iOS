/* headless test: harness ROM frames inputfile outdir  (input file: one byte per frame per pad: p0 p1) */
#include <stdio.h>
#include <stdlib.h>
#include "nes.h"
#ifdef TRACE
extern uint8_t trace_bits[4 * 64 * 8192 / 8];
#endif
int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb"); fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *rom = malloc(n); fread(rom, 1, n, f); fclose(f);
    if (!nes_load(rom, n)) { fprintf(stderr, "bad rom\n"); return 1; }
    nes_reset();
    int frames = atoi(argv[2]);
    FILE *in = argc > 3 ? fopen(argv[3], "rb") : NULL;
    FILE *out = argc > 4 ? fopen(argv[4], "wb") : NULL;      /* frames (240*256) + ram (2048) per frame */
    for (int k = 0; k < frames; k++) {
        if (in) { int a = fgetc(in), b = fgetc(in); pad_state[0] = a < 0 ? 0 : a; pad_state[1] = b < 0 ? 0 : b; }
        { static int warp = -1; if (warp < 0) { const char *e = getenv("WARP"); warp = e ? atoi(e) : 0; }
          if (warp && k >= 530 && k < 560) ram[0x727] = (uint8_t)warp; }
        nes_run_frame();
        { static FILE *wv; static int init; if (!init) { init = 1; if (getenv("WAV")) wv = fopen(getenv("WAV"), "wb"); }
          static int16_t sb[16384]; int n = apu_take_samples(sb, 16384); if (wv) fwrite(sb, 2, n, wv); }
        if (out) { fwrite(nes_frame, 1, sizeof nes_frame, out); fwrite(ram, 1, 2048, out); }
    }
#ifdef TRACE
    { const char *tp = getenv("TRACE_OUT"); FILE *tf = fopen(tp ? tp : "trace.bin", "r+b");
      static uint8_t old[sizeof trace_bits];
      if (tf) { fread(old, 1, sizeof old, tf); fseek(tf, 0, SEEK_SET); } else tf = fopen(tp ? tp : "trace.bin", "wb");
      for (size_t i = 0; i < sizeof old; i++) old[i] |= trace_bits[i];
      fwrite(old, 1, sizeof old, tf); fclose(tf); }
#endif
    fprintf(stderr, "cycles %llu native %llu interp %llu\n", (unsigned long long)cyc, (unsigned long long)native_insns, (unsigned long long)interp_insns);
    return 0;
}
