/* NES machine state shared by the runtime and the recompiled 6502 code. */
#ifndef NES_H
#define NES_H
#include <stdint.h>

extern uint8_t A, X, Y, S, P;
extern uint16_t PC;
extern uint64_t cyc;              /* CPU cycles since power-on */
extern uint64_t next_event;       /* run-loop must look at the machine at this cycle */
extern uint8_t ram[0x800];

enum { FC = 1, FZ = 2, FI = 4, FD = 8, FB = 16, FU = 32, FV = 64, FN = 128 };
#define SETNZ(v) (P = (uint8_t)((P & ~(FN | FZ)) | ((v) & FN) | ((v) ? 0 : FZ)))

uint8_t bus_read(uint16_t a);
void    bus_write(uint16_t a, uint8_t v);
extern const uint8_t *prg_map[4];  /* 8 KB PRG windows at $8000/$A000/$C000/$E000 */
extern int mapper_wrote;           /* set when $8000-$FFFF was written (bank switch) */

static inline uint8_t rd(uint16_t a) {
    if (a < 0x2000) return ram[a & 0x7FF];
    if (a >= 0x8000) return prg_map[(a >> 13) & 3][a & 0x1FFF];
    return bus_read(a);
}
static inline uint8_t zrd(uint16_t a) { return ram[a & 0xFF]; }
static inline void WR(uint16_t a, uint8_t v) {
    if (a < 0x2000) { ram[a & 0x7FF] = v; return; }
    bus_write(a, v);
}
#define PUSH(v) (ram[0x100 | S--] = (uint8_t)(v))
#define POP()   (ram[0x100 | ++S])

static inline void op_adc(uint8_t v) {
    unsigned s = A + v + (P & FC);
    P = (uint8_t)((P & ~(FC | FV)) | (s > 0xFF ? FC : 0) | ((~(A ^ v) & (A ^ s) & 0x80) ? FV : 0));
    A = (uint8_t)s; SETNZ(A);
}
static inline void op_cmp(uint8_t r, uint8_t v) {
    unsigned d = (unsigned)r - v;
    P = (uint8_t)((P & ~FC) | (r >= v ? FC : 0)); SETNZ((uint8_t)d);
}
static inline uint8_t op_asl(uint8_t v) { P = (uint8_t)((P & ~FC) | (v >> 7)); v <<= 1; SETNZ(v); return v; }
static inline uint8_t op_lsr(uint8_t v) { P = (uint8_t)((P & ~FC) | (v & 1)); v >>= 1; SETNZ(v); return v; }
static inline uint8_t op_rol(uint8_t v) { uint8_t c = P & FC; P = (uint8_t)((P & ~FC) | (v >> 7)); v = (uint8_t)((v << 1) | c); SETNZ(v); return v; }
static inline uint8_t op_ror(uint8_t v) { uint8_t c = P & FC; P = (uint8_t)((P & ~FC) | (v & 1)); v = (uint8_t)((v >> 1) | (c << 7)); SETNZ(v); return v; }
static inline uint8_t op_inc(uint8_t v) { v++; SETNZ(v); return v; }
static inline uint8_t op_dec(uint8_t v) { v--; SETNZ(v); return v; }

void cpu_step(void);
void cpu_jam(uint8_t op);

/* recompiled code lookup: native function for the instruction at PC, or NULL */
typedef void (*NativeFn)(uint16_t entry);
NativeFn native_lookup(uint16_t pc);
extern uint64_t native_insns, interp_insns;

/* machine */
int  nes_load(const uint8_t *rom, long size);
void nes_reset(void);
void nes_run_frame(void);               /* run until the PPU finishes a frame */
extern uint8_t  nes_frame[240][256];    /* palette indices (6 bit) */
extern uint8_t  pad_state[2];           /* A B Select Start Up Down Left Right (bit0..7) */
extern uint32_t rom_crc;
extern const uint8_t *prg_rom;
extern long prg_size;
int  prg_window_bank(int w);            /* which 8 KB bank is mapped at window w */
/* audio */
int  apu_take_samples(int16_t *out, int max);
#endif
