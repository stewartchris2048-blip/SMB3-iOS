"""Static recompiler: 6502 PRG banks -> C.

Usage: lift6502.py ROM trace.bin outdir

Code is discovered from a profile (PCs executed per window+bank, recorded by
the TRACE build) and extended by recursive descent. Each (window, bank) pair
becomes one C function with a label per instruction; control flow inside the
same window+bank turns into gotos. Anything else (other banks, indirect
jumps, RTS, interrupts, timing events) returns to the dispatcher, which
re-enters native code or falls back to the interpreter.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(__file__))
from ops6502 import MODES, SIZE, ENDS, BRANCH_COND, emit  # noqa: E402

rom = open(sys.argv[1], "rb").read()
trace = open(sys.argv[2], "rb").read()
outdir = sys.argv[3]
os.makedirs(outdir, exist_ok=True)

prg_banks = rom[4] * 2          # 8 KB banks
prg = rom[16:16 + prg_banks * 0x2000]

# seeds per (w, bank)
seeds = {}
for byte_i, v in enumerate(trace):
    if not v:
        continue
    for bit in range(8):
        if v >> bit & 1:
            n = byte_i * 8 + bit
            key, off = n >> 13, n & 0x1FFF
            w, bank = key // 64, key % 64
            seeds.setdefault((w, bank), set()).add(0x8000 + w * 0x2000 + off)
# the fixed last bank is always at $E000; also seed the vectors
last = prg_banks - 1
for vec in (0x1FFA, 0x1FFC, 0x1FFE):
    off = last * 0x2000 + vec
    seeds.setdefault((3, last), set()).add(prg[off] | (prg[off + 1] << 8))

# ---- static extension of the profile -------------------------------------------
# Lifting extra code can never change behaviour (the bytes come from ROM and
# are only used when that bank really is mapped there), so be generous.
DYNJUMP = 0xFE99      # JSR DynJump is followed by a table of handler addresses
home = {}
for (w, bank) in seeds:
    home.setdefault(bank, set()).add(w)
for bank in range(prg_banks):
    if bank in home:
        continue
    cnt = [0, 0, 0, 0]
    data = prg[bank * 0x2000:(bank + 1) * 0x2000]
    for i in range(len(data) - 2):
        if data[i] in (0x20, 0x4C):
            t = data[i + 1] | data[i + 2] << 8
            if 0x8000 <= t:
                cnt[(t >> 13) & 3] += 1
    best = max(range(3), key=lambda w: cnt[w])
    home[bank] = {best}
for bank, ws in home.items():
    for w in ws:
        base = 0x8000 + w * 0x2000
        data = prg[bank * 0x2000:(bank + 1) * 0x2000]
        s_ = seeds.setdefault((w, bank), set())
        for i in range(len(data) - 2):
            if data[i] in (0x20, 0x4C):
                t = data[i + 1] | data[i + 2] << 8
                if base <= t < base + 0x2000:
                    s_.add(t)

# CLI/PLP can unmask a pending IRQ: hand back to the dispatcher right after.
EXIT_AFTER = {"CLI", "PLP"}


def decode(w, bank, addr):
    base = 0x8000 + w * 0x2000
    off = addr - base
    if off < 0 or off >= 0x2000:
        return None
    op = prg[bank * 0x2000 + off]
    if op not in MODES:
        return None
    mn, mode, _, _ = MODES[op]
    n = SIZE[mode]
    if off + n > 0x2000:
        return None                     # operand spills into the next window
    b = prg[bank * 0x2000 + off: bank * 0x2000 + off + n]
    return op, mn, mode, n, (b[1] if n > 1 else 0), (b[2] if n > 2 else 0)


def discover(w, bank, roots):
    insns = {}
    work = list(roots)
    base = 0x8000 + w * 0x2000
    while work:
        a = work.pop()
        if a in insns or not (base <= a < base + 0x2000):
            continue
        d = decode(w, bank, a)
        if d is None:
            continue
        insns[a] = d
        op, mn, mode, n, b1, b2 = d
        nxt = a + n
        if mn in BRANCH_COND:
            work.append((nxt + ((b1 ^ 0x80) - 0x80)) & 0xFFFF)
            work.append(nxt)
        elif mn == "JMP" and mode == "abs":
            work.append(b1 | b2 << 8)
        elif mn == "JSR":
            t = b1 | b2 << 8
            work.append(t)
            if t == DYNJUMP:
                p = nxt
                while base <= p < base + 0x1FFF:
                    o = bank * 0x2000 + (p - base)
                    e = prg[o] | prg[o + 1] << 8
                    if not (base <= e < base + 0x2000 or e >= 0xE000):
                        break
                    if base <= e < base + 0x2000:
                        work.append(e)
                    p += 2
            else:
                work.append(nxt)
        elif mn in ENDS:
            pass
        else:
            work.append(nxt)
    return insns


def lift(w, bank, insns):
    name = f"nf_{w}_{bank:02d}"
    L = []
    L.append(f"void {name}(uint16_t entry) {{")
    L.append("    switch (entry) {")
    for a in sorted(insns):
        L.append(f"    case 0x{a:04X}: goto L_{a:04X};")
    L.append("    default: return;")
    L.append("    }")
    addrs = sorted(insns)
    for i, a in enumerate(addrs):
        op, mn, mode, n, b1, b2 = insns[a]
        nxt = (a + n) & 0xFFFF
        follow = addrs[i + 1] if i + 1 < len(addrs) else None

        def go(t):
            if t in insns:
                return f"goto L_{t:04X};"
            return f"{{ PC = 0x{t:04X}; return; }}"
        body = [f"L_{a:04X}: if (cyc >= next_event) {{ PC = 0x{a:04X}; return; }} native_insns++;"]
        sb1, sb2 = f"0x{b1:02X}", f"0x{b2:02X}"
        if mn in BRANCH_COND:
            t = (nxt + ((b1 ^ 0x80) - 0x80)) & 0xFFFF
            pen = 1 + (1 if (t ^ nxt) & 0xFF00 else 0)
            body.append(f"cyc += 2; if ({BRANCH_COND[mn]}) {{ cyc += {pen}; {go(t)} }}")
            if follow != nxt:
                body.append(go(nxt))
        elif mn == "JMP" and mode == "abs":
            body.append(f"cyc += 3; {go(b1 | b2 << 8)}")
        elif mn == "JSR":
            r = (nxt - 1) & 0xFFFF
            body.append(f"cyc += 6; PUSH(0x{r >> 8:02X}); PUSH(0x{r & 0xFF:02X}); {go(b1 | b2 << 8)}")
        elif mn in ENDS:                       # RTS, RTI, JMP (ind), BRK: PC computed at runtime
            body.append(emit(op, sb1, sb2, f"0x{nxt:04X}") + " return;")
        else:
            body.append(emit(op, sb1, sb2, f"0x{nxt:04X}"))
            if mn in EXIT_AFTER:
                body.append(f"PC = 0x{nxt:04X}; return;")
            elif follow != nxt:
                body.append(go(nxt))
        L.append("    { " + " ".join(body[1:]) + " }" if False else "    " + body[0] + " { " + " ".join(body[1:]) + " }")
    L.append("}")
    return name, "\n".join(L)


funcs = []
total = 0
for (w, bank) in sorted(seeds):
    insns = discover(w, bank, seeds[(w, bank)])
    if not insns:
        continue
    name, code = lift(w, bank, insns)
    total += len(insns)
    bm = bytearray(0x2000 // 8)
    base = 0x8000 + w * 0x2000
    for a in insns:
        o = a - base
        bm[o >> 3] |= 1 << (o & 7)
    with open(os.path.join(outdir, f"{name}.c"), "w") as f:
        f.write(f"/* generated by lift6502.py: window ${base:04X}, PRG bank {bank} */\n#include \"nes.h\"\n")
        f.write(code + "\n")
        f.write(f"const uint8_t {name}_map[1024] = {{" + ",".join(str(x) for x in bm) + "};\n")
    funcs.append((w, bank, name))

with open(os.path.join(outdir, "native_table.c"), "w") as f:
    f.write("/* generated by lift6502.py */\n#include \"nes.h\"\n")
    for w, bank, name in funcs:
        f.write(f"void {name}(uint16_t); extern const uint8_t {name}_map[1024];\n")
    import zlib
    f.write("#define LIFTED_CRC 0x%08Xu\n" % zlib.crc32(rom[16:16 + len(rom) - 16]))
    f.write("static NativeFn fn_tab[4][64];\nstatic const uint8_t *map_tab[4][64];\n")
    f.write("static void init_tab(void) {\n")
    for w, bank, name in funcs:
        f.write(f"    fn_tab[{w}][{bank}] = {name}; map_tab[{w}][{bank}] = {name}_map;\n")
    f.write("}\n")
    f.write("""NativeFn native_lookup(uint16_t pc) {
    static int inited;
    if (!inited) { init_tab(); inited = 1; }
    if (pc < 0x8000 || rom_crc != LIFTED_CRC) return 0;   /* other ROM: interpreter only */
    int w = (pc >> 13) & 3, b = prg_window_bank(w);
    const uint8_t *m = map_tab[w][b];
    unsigned o = pc & 0x1FFF;
    if (!m || !(m[o >> 3] >> (o & 7) & 1)) return 0;
    return fn_tab[w][b];
}
""")
print(f"lifted {total} instructions in {len(funcs)} bank functions")
