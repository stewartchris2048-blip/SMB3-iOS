/* NES machine for the recompiled Super Mario Bros. 3: 6502 bus, MMC3 mapper,
 * scanline PPU and APU. The CPU runs recompiled native code where available
 * (gen/native_*.c) and falls back to the interpreter everywhere else. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nes.h"

uint8_t A, X, Y, S = 0xFD, P = FI | FU;
uint16_t PC;
uint64_t cyc, next_event;
uint8_t ram[0x800];
static uint8_t wram[0x2000];
uint8_t nes_frame[240][256];
uint8_t pad_state[2];
uint64_t native_insns, interp_insns;

uint32_t rom_crc;
const uint8_t *prg_rom;
long prg_size;
static const uint8_t *chr_rom;
static uint8_t chr_ram[0x2000];
static long chr_size;
static int nprg8;                      /* number of 8 KB PRG banks */
const uint8_t *prg_map[4];
int mapper_wrote;

static int nmi_pending, frame_done;
#ifdef TRACE
uint8_t trace_bits[4 * 64 * 8192 / 8];
#endif
#include "../gen/cpu_interp.inc"
void cpu_jam(uint8_t op) { fprintf(stderr, "JAM opcode %02X at %04X\n", op, PC); PC++; cyc += 2; }

/* ================================================================ MMC3 */
static uint8_t mmc3_sel, mmc3_reg[8], mmc3_mirror, mmc3_latch, mmc3_counter, mmc3_reload, mmc3_irq_en;
static int mmc3_irq;
static int prg_bank_of[4];
static const uint8_t *chr_map[8];      /* 1 KB CHR windows */

int prg_window_bank(int w) { return prg_bank_of[w]; }
static void mmc3_update(void) {
    int second_last = nprg8 - 2, last = nprg8 - 1;
    int r6 = mmc3_reg[6] % nprg8, r7 = mmc3_reg[7] % nprg8;
    if (mmc3_sel & 0x40) { prg_bank_of[0] = second_last; prg_bank_of[2] = r6; }
    else { prg_bank_of[0] = r6; prg_bank_of[2] = second_last; }
    prg_bank_of[1] = r7; prg_bank_of[3] = last;
    for (int w = 0; w < 4; w++) prg_map[w] = prg_rom + (long)prg_bank_of[w] * 0x2000;
    const uint8_t *chr = chr_size ? chr_rom : chr_ram;
    long n1k = chr_size ? chr_size / 0x400 : 8;
    int b[8];
    b[0] = mmc3_reg[0] & 0xFE; b[1] = mmc3_reg[0] | 1; b[2] = mmc3_reg[1] & 0xFE; b[3] = mmc3_reg[1] | 1;
    b[4] = mmc3_reg[2]; b[5] = mmc3_reg[3]; b[6] = mmc3_reg[4]; b[7] = mmc3_reg[5];
    for (int k = 0; k < 8; k++) {
        int slot = (mmc3_sel & 0x80) ? (k ^ 4) : k;
        chr_map[slot] = chr + (long)(b[k] % n1k) * 0x400;
    }
}
static void mmc3_write(uint16_t a, uint8_t v) {
    switch (a & 0xE001) {
    case 0x8000: mmc3_sel = v; mmc3_update(); break;
    case 0x8001: mmc3_reg[mmc3_sel & 7] = v; mmc3_update(); break;
    case 0xA000: mmc3_mirror = v & 1; break;
    case 0xA001: break;
    case 0xC000: mmc3_latch = v; break;
    case 0xC001: mmc3_counter = 0; mmc3_reload = 1; break;
    case 0xE000: mmc3_irq_en = 0; mmc3_irq = 0; break;
    case 0xE001: mmc3_irq_en = 1; break;
    }
}
static void mmc3_clock(void) {
    if (mmc3_counter == 0 || mmc3_reload) { mmc3_counter = mmc3_latch; mmc3_reload = 0; }
    else mmc3_counter--;
    if (mmc3_counter == 0 && mmc3_irq_en) { mmc3_irq = 1; next_event = 0; }
}

/* ================================================================ PPU */
static uint8_t ppu_ctrl, ppu_mask, ppu_status, oam_addr, oam[256], vram[0x800], pal[32];
static uint16_t vreg, treg;
static uint8_t fine_x, wlatch, rbuf, openbus;
static int line = 0, dot = 0;          /* 262 lines x 341 dots */
static uint64_t ppu_clock;             /* dots since power-on */
static int odd_frame;
static uint64_t frame_count;

static inline uint8_t chr_rd(uint16_t a) { return chr_map[(a >> 10) & 7][a & 0x3FF]; }
static inline uint16_t nt_index(uint16_t a) {
    a &= 0xFFF;
    if (mmc3_mirror == 0) return a & 0x7FF;                         /* vertical */
    return (uint16_t)(((a >> 1) & 0x400) | (a & 0x3FF));             /* horizontal */
}
static uint8_t ppu_mem_rd(uint16_t a) {
    a &= 0x3FFF;
    if (a < 0x2000) return chr_rd(a);
    if (a < 0x3F00) return vram[nt_index(a)];
    a &= 0x1F; if ((a & 0x13) == 0x10) a &= 0x0F;
    return pal[a];
}
static void ppu_mem_wr(uint16_t a, uint8_t v) {
    a &= 0x3FFF;
    if (a < 0x2000) { if (!chr_size) chr_ram[a] = v; return; }
    if (a < 0x3F00) { vram[nt_index(a)] = v; return; }
    a &= 0x1F; if ((a & 0x13) == 0x10) a &= 0x0F;
    pal[a] = v & 0x3F;
}
static inline int rendering(void) { return (ppu_mask & 0x18) != 0; }

static void render_line(int y) {
    uint8_t bgpix[256 + 16], bgopaque[256 + 16];
    uint8_t *out = nes_frame[y];
    uint8_t backdrop = pal[0];
    if (!rendering()) { memset(out, backdrop, 256); return; }
    memset(bgopaque, 0, sizeof bgopaque);
    if (ppu_mask & 0x08) {
        uint16_t vv = vreg;
        int fy = (vv >> 12) & 7;
        uint16_t bgtab = (ppu_ctrl & 0x10) ? 0x1000 : 0;
        for (int t = 0; t < 33; t++) {
            uint16_t nta = 0x2000 | (vv & 0x0FFF);
            uint8_t tile = vram[nt_index(nta)];
            uint16_t ata = 0x23C0 | (vv & 0x0C00) | ((vv >> 4) & 0x38) | ((vv >> 2) & 0x07);
            uint8_t at = vram[nt_index(ata)];
            int shift = ((vv >> 4) & 4) | (vv & 2);
            uint8_t palhi = (uint8_t)(((at >> shift) & 3) << 2);
            uint16_t pa = bgtab + tile * 16 + fy;
            uint8_t lo = chr_rd(pa), hi = chr_rd(pa + 8);
            for (int i = 0; i < 8; i++) {
                int px = t * 8 + i - fine_x;
                if (px < 0 || px >= 256) continue;
                int c = ((lo >> (7 - i)) & 1) | (((hi >> (7 - i)) & 1) << 1);
                bgpix[px] = c ? (palhi | c) : 0;
                bgopaque[px] = c != 0;
            }
            if ((vv & 0x1F) == 31) { vv &= ~0x1F; vv ^= 0x0400; } else vv++;
        }
        if (!(ppu_mask & 0x02)) for (int i = 0; i < 8; i++) { bgpix[i] = 0; bgopaque[i] = 0; }
    } else memset(bgpix, 0, 256);
    for (int x = 0; x < 256; x++) out[x] = bgpix[x] ? pal[bgpix[x]] : backdrop;
    if (ppu_mask & 0x10) {
        int h = (ppu_ctrl & 0x20) ? 16 : 8;
        int found = 0, idx[8];
        for (int s = 0; s < 64 && found < 8; s++) {
            int row = y - (oam[s * 4] + 1);
            if (row >= 0 && row < h) idx[found++] = s;
        }
        if (found == 8) {             /* overflow flag (simplified) */
            int more = 0;
            for (int s = idx[7] + 1; s < 64; s++) { int row = y - (oam[s * 4] + 1); if (row >= 0 && row < h) { more = 1; break; } }
            if (more) ppu_status |= 0x20;
        }
        uint8_t drawn[256]; memset(drawn, 0, sizeof drawn);
        for (int k = 0; k < found; k++) {
            int s = idx[k];
            uint8_t sy = oam[s * 4], tile = oam[s * 4 + 1], attr = oam[s * 4 + 2], sx = oam[s * 4 + 3];
            int row = y - (sy + 1);
            if (attr & 0x80) row = h - 1 - row;
            uint16_t pa;
            if (h == 16) pa = (uint16_t)(((tile & 1) ? 0x1000 : 0) + (tile & 0xFE) * 16 + (row >= 8 ? 16 : 0) + (row & 7));
            else pa = (uint16_t)(((ppu_ctrl & 0x08) ? 0x1000 : 0) + tile * 16 + row);
            uint8_t lo = chr_rd(pa), hi = chr_rd(pa + 8);
            for (int i = 0; i < 8; i++) {
                int x = sx + i;
                if (x > 255) break;
                int bit = (attr & 0x40) ? i : 7 - i;
                int c = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                if (!c) continue;
                if (x < 8 && !(ppu_mask & 0x04)) continue;
                if (s == 0 && bgopaque[x] && x != 255) ppu_status |= 0x40;
                if (drawn[x]) continue;
                drawn[x] = 1;
                if ((attr & 0x20) && bgopaque[x]) continue;
                out[x] = pal[0x10 | ((attr & 3) << 2) | c];
            }
        }
    }
    if (ppu_mask & 0x01) for (int x = 0; x < 256; x++) out[x] &= 0x30;
}
static void inc_y(void) {
    if ((vreg & 0x7000) != 0x7000) vreg += 0x1000;
    else {
        vreg &= ~0x7000;
        int cy = (vreg >> 5) & 0x1F;
        if (cy == 29) { cy = 0; vreg ^= 0x0800; } else if (cy == 31) cy = 0; else cy++;
        vreg = (uint16_t)((vreg & ~0x03E0) | (cy << 5));
    }
}
static void ppu_dot(void) {
    if (line < 240) {
        if (dot == 256 && rendering()) { render_line(line); inc_y(); }
        else if (dot == 256) render_line(line);
        if (dot == 257 && rendering()) vreg = (uint16_t)((vreg & ~0x041F) | (treg & 0x041F));
        if (dot == 260 && rendering()) mmc3_clock();
    } else if (line == 241 && dot == 1) {
        ppu_status |= 0x80;
        if (ppu_ctrl & 0x80) { nmi_pending = 1; next_event = 0; }
    } else if (line == 261) {
        if (dot == 1) ppu_status &= ~0xE0;
        if (dot == 257 && rendering()) vreg = (uint16_t)((vreg & ~0x041F) | (treg & 0x041F));
        if (dot == 260 && rendering()) mmc3_clock();
        if (dot == 304 && rendering()) vreg = (uint16_t)((vreg & ~0x7BE0) | (treg & 0x7BE0));
        if (dot == 339 && odd_frame && rendering()) dot++;      /* skipped dot on odd frames */
    }
    if (++dot > 340) {
        dot = 0;
        if (++line > 261) { line = 0; odd_frame ^= 1; frame_done = 1; frame_count++; }
    }
    ppu_clock++;
}
static void ppu_catchup(void) { while (ppu_clock < cyc * 3) ppu_dot(); }

/* next CPU cycle at which the PPU does something the CPU must react to */
static uint64_t ppu_next_cycle(void) {
    /* walk forward to the next dot of interest: x,260 when rendering (IRQ), 241,1 (NMI), frame end */
    int l = line, d = dot;
    uint64_t n = 0;
    for (;;) {
        int target;
        if ((l < 240 || l == 261) && d < 260 && rendering()) target = 260;
        else if (l == 241 && d < 1) target = 1;
        else { n += (uint64_t)(341 - d); d = 0; if (++l > 261) { l = 0; break; } continue; }
        n += (uint64_t)(target - d);
        break;
    }
    return (ppu_clock + n + 2) / 3 + 1;
}

static uint8_t ppu_reg_read(uint16_t a) {
    ppu_catchup();
    switch (a & 7) {
    case 2: { uint8_t v = (uint8_t)((ppu_status & 0xE0) | (openbus & 0x1F)); ppu_status &= ~0x80; wlatch = 0; openbus = v; return v; }
    case 4: return openbus = oam[oam_addr];
    case 7: {
        uint8_t v;
        if ((vreg & 0x3FFF) >= 0x3F00) { v = ppu_mem_rd(vreg); rbuf = ppu_mem_rd(vreg - 0x1000); }
        else { v = rbuf; rbuf = ppu_mem_rd(vreg); }
        vreg += (ppu_ctrl & 0x04) ? 32 : 1;
        return openbus = v;
    }
    }
    return openbus;
}
static void ppu_reg_write(uint16_t a, uint8_t v) {
    ppu_catchup();
    openbus = v;
    switch (a & 7) {
    case 0: {
        uint8_t was = ppu_ctrl;
        ppu_ctrl = v; treg = (uint16_t)((treg & 0xF3FF) | ((v & 3) << 10));
        if (!(was & 0x80) && (v & 0x80) && (ppu_status & 0x80)) { nmi_pending = 1; next_event = 0; }
        break; }
    case 1: ppu_mask = v; break;
    case 3: oam_addr = v; break;
    case 4: oam[oam_addr++] = v; break;
    case 5:
        if (!wlatch) { treg = (uint16_t)((treg & ~0x1F) | (v >> 3)); fine_x = v & 7; }
        else treg = (uint16_t)((treg & 0x8C1F) | ((v & 7) << 12) | ((v & 0xF8) << 2));
        wlatch ^= 1; break;
    case 6:
        if (!wlatch) treg = (uint16_t)((treg & 0x00FF) | ((v & 0x3F) << 8));
        else { treg = (uint16_t)((treg & 0xFF00) | v); vreg = treg; }
        wlatch ^= 1; break;
    case 7: ppu_mem_wr(vreg, v); vreg += (ppu_ctrl & 0x04) ? 32 : 1; break;
    }
    next_event = 0;                    /* scroll/ctrl changes can move the next event */
}

/* ================================================================ APU */
static const uint8_t LEN_TAB[32] = {10,254,20,2,40,4,80,6,160,8,60,10,14,12,26,14,12,16,24,18,48,20,96,22,192,24,72,26,16,28,32,30};
static const uint8_t DUTY[4][8] = {{0,1,0,0,0,0,0,0},{0,1,1,0,0,0,0,0},{0,1,1,1,1,0,0,0},{1,0,0,1,1,1,1,1}};
static const uint8_t TRI[32] = {15,14,13,12,11,10,9,8,7,6,5,4,3,2,1,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
static const uint16_t NOISE_P[16] = {4,8,16,32,64,96,128,160,202,254,380,508,762,1016,2034,4068};
static const uint16_t DMC_P[16] = {428,380,340,320,286,254,226,214,190,160,142,128,106,84,72,54};

typedef struct {
    int enabled, duty, seq, timer, period, len, halt, cvol, vol, env_start, env_div, env_vol;
    int sw_en, sw_per, sw_neg, sw_shift, sw_reload, sw_div, ones;
} Pulse;
static Pulse pu[2];
static struct { int enabled, timer, period, seq, len, halt, lin, lin_reload_val, lin_reload; } tri;
static struct { int enabled, timer, period, mode, lfsr, len, halt, cvol, vol, env_start, env_div, env_vol; } noi;
static struct { int enabled, irq_en, loop, period, timer, addr0, len0, addr, left, buf, buf_full, shift, bits, out, silent; int irq; } dmc;
static int fc_mode, fc_inhibit, fc_irq, fc_cycle;
static uint64_t apu_clock;
static double sample_acc;
#define OUT_RATE 44100
static int16_t sbuf[16384];
static int sbuf_n;
static double hp_prev_in, hp_prev_out, lp_out, mix_acc;
static int mix_n;

static void env_clock(int *start, int *div, int *vol, int period, int loop) {
    if (*start) { *start = 0; *vol = 15; *div = period; }
    else if (*div == 0) { *div = period; if (*vol) (*vol)--; else if (loop) *vol = 15; }
    else (*div)--;
}
static int sweep_target(Pulse *p) {
    int ch = p->period >> p->sw_shift;
    if (p->sw_neg) return p->period - ch - p->ones;
    return p->period + ch;
}
static void quarter_frame(void) {
    for (int k = 0; k < 2; k++) env_clock(&pu[k].env_start, &pu[k].env_div, &pu[k].env_vol, pu[k].vol, pu[k].halt);
    env_clock(&noi.env_start, &noi.env_div, &noi.env_vol, noi.vol, noi.halt);
    if (tri.lin_reload) tri.lin = tri.lin_reload_val; else if (tri.lin) tri.lin--;
    if (!tri.halt) tri.lin_reload = 0;
}
static void half_frame(void) {
    for (int k = 0; k < 2; k++) {
        Pulse *p = &pu[k];
        if (!p->halt && p->len) p->len--;
        int t = sweep_target(p);
        if (p->sw_div == 0 && p->sw_en && p->sw_shift && p->period >= 8 && t <= 0x7FF) p->period = t;
        if (p->sw_div == 0 || p->sw_reload) { p->sw_div = p->sw_per; p->sw_reload = 0; } else p->sw_div--;
    }
    if (!tri.halt && tri.len) tri.len--;
    if (!noi.halt && noi.len) noi.len--;
}
static void dmc_fetch(void) {
    if (!dmc.buf_full && dmc.left) {
        dmc.buf = rd((uint16_t)dmc.addr); dmc.buf_full = 1;
        dmc.addr = dmc.addr == 0xFFFF ? 0x8000 : dmc.addr + 1;
        if (--dmc.left == 0) {
            if (dmc.loop) { dmc.addr = dmc.addr0; dmc.left = dmc.len0; }
            else if (dmc.irq_en) dmc.irq = 1;
        }
    }
}
static int pulse_out(Pulse *p) {
    if (!p->len || p->period < 8 || sweep_target(p) > 0x7FF) return 0;
    if (!DUTY[p->duty][p->seq]) return 0;
    return p->cvol ? p->vol : p->env_vol;
}
static void apu_cycle(void) {
    /* timers: pulse/noise/DMC every other CPU cycle, triangle every cycle */
    if (tri.timer == 0) { tri.timer = tri.period; if (tri.len && tri.lin && tri.period > 1) tri.seq = (tri.seq + 1) & 31; } else tri.timer--;
    if (apu_clock & 1) {
        for (int k = 0; k < 2; k++) { if (pu[k].timer == 0) { pu[k].timer = pu[k].period; pu[k].seq = (pu[k].seq + 7) & 7; } else pu[k].timer--; }
        if (noi.timer == 0) {
            noi.timer = noi.period;
            int fb = (noi.lfsr & 1) ^ ((noi.lfsr >> (noi.mode ? 6 : 1)) & 1);
            noi.lfsr = (noi.lfsr >> 1) | (fb << 14);
        } else noi.timer--;
    }
    if (dmc.timer == 0) {
        dmc.timer = dmc.period - 1;
        if (!dmc.silent) { if (dmc.shift & 1) { if (dmc.out <= 125) dmc.out += 2; } else if (dmc.out >= 2) dmc.out -= 2; }
        dmc.shift >>= 1;
        if (--dmc.bits <= 0) {
            dmc.bits = 8;
            if (dmc.buf_full) { dmc.silent = 0; dmc.shift = dmc.buf; dmc.buf_full = 0; dmc_fetch(); }
            else dmc.silent = 1;
        }
    } else dmc.timer--;
    /* frame counter (CPU cycles) */
    fc_cycle++;
    if (fc_mode == 0) {
        if (fc_cycle == 7457 || fc_cycle == 22371) quarter_frame();
        else if (fc_cycle == 14913) { quarter_frame(); half_frame(); }
        else if (fc_cycle == 29829) { quarter_frame(); half_frame(); if (!fc_inhibit) fc_irq = 1; }
        else if (fc_cycle >= 29830) fc_cycle = 0;
    } else {
        if (fc_cycle == 7457 || fc_cycle == 22371) quarter_frame();
        else if (fc_cycle == 14913 || fc_cycle == 37281) { quarter_frame(); half_frame(); }
        else if (fc_cycle >= 37282) fc_cycle = 0;
    }
    /* mix every cycle and box-filter down to the output rate (cuts aliasing) */
    {
        static float pulse_tab[31], tnd_tab[203];
        static int tabs;
        if (!tabs) {
            tabs = 1;
            for (int k = 1; k < 31; k++) pulse_tab[k] = 95.52f / (8128.0f / k + 100.0f);
            for (int k = 1; k < 203; k++) tnd_tab[k] = 163.67f / (24329.0f / k + 100.0f);
        }
        int p1 = pulse_out(&pu[0]), p2 = pulse_out(&pu[1]);
        int t = TRI[tri.seq];
        int n = (noi.len && !(noi.lfsr & 1)) ? (noi.cvol ? noi.vol : noi.env_vol) : 0;
        mix_acc += pulse_tab[p1 + p2] + tnd_tab[3 * t + 2 * n + dmc.out];
        mix_n++;
    }
    sample_acc += OUT_RATE;
    if (sample_acc >= 1789773.0) {
        sample_acc -= 1789773.0;
        double s = mix_acc / mix_n; mix_acc = 0; mix_n = 0;
        /* DC-blocking high pass + gentle low pass, like the console's output stage */
        double hp = s - hp_prev_in + 0.996 * hp_prev_out; hp_prev_in = s; hp_prev_out = hp;
        lp_out += (hp - lp_out) * 0.75;
        int v = (int)(lp_out * 32000.0 * 1.8);
        if (v > 32767) v = 32767; if (v < -32768) v = -32768;
        if (sbuf_n < 16384 - 2) { sbuf[sbuf_n++] = (int16_t)v; sbuf[sbuf_n++] = (int16_t)v; }
    }
    apu_clock++;
}
static void apu_catchup(void) { while (apu_clock < cyc) apu_cycle(); }
int apu_take_samples(int16_t *out, int max) {
    int n = sbuf_n < max ? sbuf_n : max;
    memcpy(out, sbuf, (size_t)n * 2);
    memmove(sbuf, sbuf + n, (size_t)(sbuf_n - n) * 2);
    sbuf_n -= n;
    return n;
}
static void pulse_write(Pulse *p, int r, uint8_t v) {
    switch (r) {
    case 0: p->duty = v >> 6; p->halt = (v >> 5) & 1; p->cvol = (v >> 4) & 1; p->vol = v & 15; break;
    case 1: p->sw_en = v >> 7; p->sw_per = (v >> 4) & 7; p->sw_neg = (v >> 3) & 1; p->sw_shift = v & 7; p->sw_reload = 1; break;
    case 2: p->period = (p->period & 0x700) | v; break;
    case 3: p->period = (p->period & 0xFF) | ((v & 7) << 8); if (p->enabled) p->len = LEN_TAB[v >> 3]; p->seq = 0; p->env_start = 1; break;
    }
}
static void apu_write(uint16_t a, uint8_t v) {
    apu_catchup();
    switch (a) {
    case 0x4000: case 0x4001: case 0x4002: case 0x4003: pulse_write(&pu[0], a & 3, v); break;
    case 0x4004: case 0x4005: case 0x4006: case 0x4007: pulse_write(&pu[1], a & 3, v); break;
    case 0x4008: tri.halt = v >> 7; tri.lin_reload_val = v & 0x7F; break;
    case 0x400A: tri.period = (tri.period & 0x700) | v; break;
    case 0x400B: tri.period = (tri.period & 0xFF) | ((v & 7) << 8); if (tri.enabled) tri.len = LEN_TAB[v >> 3]; tri.lin_reload = 1; break;
    case 0x400C: noi.halt = (v >> 5) & 1; noi.cvol = (v >> 4) & 1; noi.vol = v & 15; break;
    case 0x400E: noi.mode = v >> 7; noi.period = NOISE_P[v & 15]; break;
    case 0x400F: if (noi.enabled) noi.len = LEN_TAB[v >> 3]; noi.env_start = 1; break;
    case 0x4010: dmc.irq_en = v >> 7; dmc.loop = (v >> 6) & 1; dmc.period = DMC_P[v & 15]; if (!dmc.irq_en) dmc.irq = 0; break;
    case 0x4011: dmc.out = v & 0x7F; break;
    case 0x4012: dmc.addr0 = 0xC000 + v * 64; break;
    case 0x4013: dmc.len0 = v * 16 + 1; break;
    case 0x4015:
        pu[0].enabled = v & 1; if (!pu[0].enabled) pu[0].len = 0;
        pu[1].enabled = (v >> 1) & 1; if (!pu[1].enabled) pu[1].len = 0;
        tri.enabled = (v >> 2) & 1; if (!tri.enabled) tri.len = 0;
        noi.enabled = (v >> 3) & 1; if (!noi.enabled) noi.len = 0;
        dmc.irq = 0;
        if (v & 0x10) { if (!dmc.left) { dmc.addr = dmc.addr0; dmc.left = dmc.len0; dmc_fetch(); } } else dmc.left = 0;
        break;
    case 0x4017:
        fc_mode = v >> 7; fc_inhibit = (v >> 6) & 1; if (fc_inhibit) fc_irq = 0; fc_cycle = 0;
        if (fc_mode) { quarter_frame(); half_frame(); }
        break;
    }
}
static uint8_t apu_status(void) {
    apu_catchup();
    uint8_t v = (uint8_t)((pu[0].len ? 1 : 0) | (pu[1].len ? 2 : 0) | (tri.len ? 4 : 0) | (noi.len ? 8 : 0) |
                (dmc.left ? 16 : 0) | (fc_irq ? 64 : 0) | (dmc.irq ? 128 : 0));
    fc_irq = 0;
    return v;
}

/* ================================================================ bus */
static uint8_t pad_shift[2], pad_strobe;
uint8_t bus_read(uint16_t a) {
    if (a < 0x2000) return ram[a & 0x7FF];
    if (a < 0x4000) return ppu_reg_read(a);
    if (a == 0x4015) return apu_status();
    if (a == 0x4016 || a == 0x4017) {
        int k = a & 1;
        uint8_t v;
        if (pad_strobe) v = pad_state[k] & 1;
        else { v = pad_shift[k] & 1; pad_shift[k] = (uint8_t)((pad_shift[k] >> 1) | 0x80); }
        return (uint8_t)(v | 0x40);
    }
    if (a >= 0x6000 && a < 0x8000) return wram[a & 0x1FFF];
    if (a >= 0x8000) return prg_map[(a >> 13) & 3][a & 0x1FFF];
    return 0;
}
void bus_write(uint16_t a, uint8_t v) {
    if (a < 0x2000) { ram[a & 0x7FF] = v; return; }
    if (a < 0x4000) { ppu_reg_write(a, v); return; }
    if (a == 0x4014) {                                 /* OAM DMA */
        ppu_catchup();
        for (int k = 0; k < 256; k++) oam[(oam_addr + k) & 0xFF] = rd((uint16_t)((v << 8) | k));
        cyc += 513 + (cyc & 1);
        next_event = 0;
        return;
    }
    if (a == 0x4016) {
        pad_strobe = v & 1;
        if (pad_strobe) { pad_shift[0] = pad_state[0]; pad_shift[1] = pad_state[1]; }
        else { pad_shift[0] = pad_state[0]; pad_shift[1] = pad_state[1]; }
        return;
    }
    if (a < 0x4018) { apu_write(a, v); return; }
    if (a >= 0x6000 && a < 0x8000) { wram[a & 0x1FFF] = v; return; }
    if (a >= 0x8000) {
        ppu_catchup();                                 /* CHR/mirroring change takes effect now */
        mmc3_write(a, v);
        mapper_wrote = 1;
        next_event = 0;
    }
}

/* ================================================================ machine */
int nes_load(const uint8_t *rom, long size) {
    if (size < 16 || memcmp(rom, "NES\x1A", 4)) return 0;
    int mapper = (rom[6] >> 4) | (rom[7] & 0xF0);
    if (mapper != 4) return 0;
    long prg = rom[4] * 16384L, chr = rom[5] * 8192L;
    long off = 16 + ((rom[6] & 4) ? 512 : 0);
    if (off + prg + chr > size) return 0;
    prg_rom = rom + off; prg_size = prg; nprg8 = (int)(prg / 0x2000);
    chr_rom = rom + off + prg; chr_size = chr;
    {   /* CRC-32 of PRG+CHR: native code is only used with the exact ROM it was lifted from */
        uint32_t c = 0xFFFFFFFFu;
        for (long i = 0; i < prg + chr; i++) { c ^= rom[off + i]; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1))); }
        rom_crc = ~c;
    }
    return 1;
}
void nes_reset(void) {
    memset(ram, 0, sizeof ram);
    mmc3_sel = 0; memset(mmc3_reg, 0, sizeof mmc3_reg);
    mmc3_reg[6] = 0; mmc3_reg[7] = 1;
    mmc3_update();
    noi.lfsr = 1; dmc.period = DMC_P[0]; dmc.bits = 8; dmc.silent = 1;
    A = X = Y = 0; S = 0xFD; P = FI | FU;
    PC = (uint16_t)(rd(0xFFFC) | (rd(0xFFFD) << 8));
    cyc = 7; ppu_clock = 21; next_event = 0;
}
static void interrupt(uint16_t vec, int brk) {
    PUSH(PC >> 8); PUSH(PC & 0xFF); PUSH((P & ~FB) | FU | (brk ? FB : 0));
    P |= FI;
    PC = (uint16_t)(rd(vec) | (rd(vec + 1) << 8));
    cyc += 7;
}

void nes_run_frame(void) {
    frame_done = 0;
    while (!frame_done) {
        if (cyc >= next_event) {
            ppu_catchup();
            apu_catchup();
            if (frame_done) break;
            next_event = ppu_next_cycle();
            mapper_wrote = 0;
        }
        if (nmi_pending) { nmi_pending = 0; interrupt(0xFFFA, 0); continue; }
        if ((mmc3_irq || fc_irq || dmc.irq) && !(P & FI)) { interrupt(0xFFFE, 0); continue; }
        NativeFn f = native_lookup(PC);
        if (f) f(PC);
        else {
#ifdef TRACE
            if (PC >= 0x8000) { int w = (PC >> 13) & 3; long bit = ((long)(w * 64 + prg_bank_of[w]) << 13) | (PC & 0x1FFF); trace_bits[bit >> 3] |= (uint8_t)(1 << (bit & 7)); }
#endif
            cpu_step(); interp_insns++;
        }
    }
    ppu_catchup();
    apu_catchup();
}
