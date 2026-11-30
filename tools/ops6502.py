"""Single source of truth for 6502 instruction semantics.

emit(op, ...) returns the C code for one instruction. The interpreter
(cpu_step) and the static recompiler both use it, so recompiled code and
the fallback interpreter always behave identically.
"""

MODES = {}   # opcode -> (mnemonic, mode, cycles, page_penalty)


def _t(ops, mn, mode, cyc, pen=0):
    for o in ops if isinstance(ops, list) else [ops]:
        MODES[o] = (mn, mode, cyc, pen)


# loads / stores
_t(0xA9, "LDA", "imm", 2); _t(0xA5, "LDA", "zp", 3); _t(0xB5, "LDA", "zpx", 4); _t(0xAD, "LDA", "abs", 4)
_t(0xBD, "LDA", "abx", 4, 1); _t(0xB9, "LDA", "aby", 4, 1); _t(0xA1, "LDA", "izx", 6); _t(0xB1, "LDA", "izy", 5, 1)
_t(0xA2, "LDX", "imm", 2); _t(0xA6, "LDX", "zp", 3); _t(0xB6, "LDX", "zpy", 4); _t(0xAE, "LDX", "abs", 4); _t(0xBE, "LDX", "aby", 4, 1)
_t(0xA0, "LDY", "imm", 2); _t(0xA4, "LDY", "zp", 3); _t(0xB4, "LDY", "zpx", 4); _t(0xAC, "LDY", "abs", 4); _t(0xBC, "LDY", "abx", 4, 1)
_t(0x85, "STA", "zp", 3); _t(0x95, "STA", "zpx", 4); _t(0x8D, "STA", "abs", 4); _t(0x9D, "STA", "abx", 5)
_t(0x99, "STA", "aby", 5); _t(0x81, "STA", "izx", 6); _t(0x91, "STA", "izy", 6)
_t(0x86, "STX", "zp", 3); _t(0x96, "STX", "zpy", 4); _t(0x8E, "STX", "abs", 4)
_t(0x84, "STY", "zp", 3); _t(0x94, "STY", "zpx", 4); _t(0x8C, "STY", "abs", 4)
# arithmetic / logic (read)
for mn, base in (("ORA", 0x00), ("AND", 0x20), ("EOR", 0x40), ("ADC", 0x60), ("CMP", 0xC0), ("SBC", 0xE0)):
    _t(base + 0x09, mn, "imm", 2); _t(base + 0x05, mn, "zp", 3); _t(base + 0x15, mn, "zpx", 4)
    _t(base + 0x0D, mn, "abs", 4); _t(base + 0x1D, mn, "abx", 4, 1); _t(base + 0x19, mn, "aby", 4, 1)
    _t(base + 0x01, mn, "izx", 6); _t(base + 0x11, mn, "izy", 5, 1)
_t(0xEB, "SBC", "imm", 2)                                    # unofficial alias
_t(0xE0, "CPX", "imm", 2); _t(0xE4, "CPX", "zp", 3); _t(0xEC, "CPX", "abs", 4)
_t(0xC0, "CPY", "imm", 2); _t(0xC4, "CPY", "zp", 3); _t(0xCC, "CPY", "abs", 4)
_t(0x24, "BIT", "zp", 3); _t(0x2C, "BIT", "abs", 4)
# read-modify-write
for mn, base in (("ASL", 0x00), ("ROL", 0x20), ("LSR", 0x40), ("ROR", 0x60)):
    _t(base + 0x0A, mn, "acc", 2); _t(base + 0x06, mn, "zp", 5); _t(base + 0x16, mn, "zpx", 6)
    _t(base + 0x0E, mn, "abs", 6); _t(base + 0x1E, mn, "abx", 7)
_t(0xE6, "INC", "zp", 5); _t(0xF6, "INC", "zpx", 6); _t(0xEE, "INC", "abs", 6); _t(0xFE, "INC", "abx", 7)
_t(0xC6, "DEC", "zp", 5); _t(0xD6, "DEC", "zpx", 6); _t(0xCE, "DEC", "abs", 6); _t(0xDE, "DEC", "abx", 7)
# implied
for o, mn in ((0x18, "CLC"), (0x38, "SEC"), (0x58, "CLI"), (0x78, "SEI"), (0xB8, "CLV"), (0xD8, "CLD"), (0xF8, "SED"),
              (0xAA, "TAX"), (0xA8, "TAY"), (0x8A, "TXA"), (0x98, "TYA"), (0xBA, "TSX"), (0x9A, "TXS"),
              (0xE8, "INX"), (0xC8, "INY"), (0xCA, "DEX"), (0x88, "DEY"), (0xEA, "NOP")):
    _t(o, mn, "imp", 2)
_t(0x48, "PHA", "imp", 3); _t(0x08, "PHP", "imp", 3); _t(0x68, "PLA", "imp", 4); _t(0x28, "PLP", "imp", 4)
# control
_t(0x4C, "JMP", "abs", 3); _t(0x6C, "JMP", "ind", 5); _t(0x20, "JSR", "abs", 6)
_t(0x60, "RTS", "imp", 6); _t(0x40, "RTI", "imp", 6); _t(0x00, "BRK", "imp", 7)
for o, mn in ((0x10, "BPL"), (0x30, "BMI"), (0x50, "BVC"), (0x70, "BVS"), (0x90, "BCC"), (0xB0, "BCS"), (0xD0, "BNE"), (0xF0, "BEQ")):
    _t(o, mn, "rel", 2)
# common unofficial NOPs (treated as NOP with operands)
for o in (0x1A, 0x3A, 0x5A, 0x7A, 0xDA, 0xFA):
    _t(o, "NOP", "imp", 2)
for o in (0x80, 0x82, 0x89, 0xC2, 0xE2):
    _t(o, "NOP", "imm", 2)
for o in (0x04, 0x44, 0x64):
    _t(o, "NOPR", "zp", 3)
for o in (0x14, 0x34, 0x54, 0x74, 0xD4, 0xF4):
    _t(o, "NOPR", "zpx", 4)
_t(0x0C, "NOPR", "abs", 4)
for o in (0x1C, 0x3C, 0x5C, 0x7C, 0xDC, 0xFC):
    _t(o, "NOPR", "abx", 4, 1)

SIZE = {"imp": 1, "acc": 1, "imm": 2, "zp": 2, "zpx": 2, "zpy": 2, "rel": 2, "izx": 2, "izy": 2,
        "abs": 3, "abx": 3, "aby": 3, "ind": 3}
BRANCH_COND = {"BPL": "!(P & FN)", "BMI": "(P & FN)", "BVC": "!(P & FV)", "BVS": "(P & FV)",
               "BCC": "!(P & FC)", "BCS": "(P & FC)", "BNE": "!(P & FZ)", "BEQ": "(P & FZ)"}
READS = {"LDA", "LDX", "LDY", "ORA", "AND", "EOR", "ADC", "SBC", "CMP", "CPX", "CPY", "BIT", "NOPR"}
RMW = {"ASL", "LSR", "ROL", "ROR", "INC", "DEC"}
# instructions that end straight-line code
ENDS = {"JMP", "JSR", "RTS", "RTI", "BRK"}


def addr_expr(mode, b1, b2, pen):
    """C statements computing `a` (effective address). b1/b2 are C expressions."""
    w = f"({b1} | ({b2} << 8))"
    if mode == "zp":
        return f"uint16_t a = {b1};"
    if mode == "zpx":
        return f"uint16_t a = ({b1} + X) & 0xFF;"
    if mode == "zpy":
        return f"uint16_t a = ({b1} + Y) & 0xFF;"
    if mode == "abs":
        return f"uint16_t a = {w};"
    if mode in ("abx", "aby"):
        r = "X" if mode == "abx" else "Y"
        s = f"uint16_t base = {w}; uint16_t a = base + {r};"
        if pen:
            s += " if ((base ^ a) & 0xFF00) cyc++;"
        else:
            s += " (void)base;"
        return s
    if mode == "izx":
        return f"uint8_t t = ({b1} + X) & 0xFF; uint16_t a = ram[t] | (ram[(t + 1) & 0xFF] << 8);"
    if mode == "izy":
        s = f"uint16_t base = ram[{b1}] | (ram[({b1} + 1) & 0xFF] << 8); uint16_t a = base + Y;"
        if pen:
            s += " if ((base ^ a) & 0xFF00) cyc++;"
        else:
            s += " (void)base;"
        return s
    raise ValueError(mode)


def emit(op, b1="b1", b2="b2", pcn="pcn"):
    """C code for opcode `op`. pcn = address of the next instruction.
    The code always leaves PC correct for control-flow instructions and
    leaves it untouched otherwise (the caller sets PC = pcn)."""
    if op not in MODES:
        return f"cpu_jam({op});"
    mn, mode, cyc, pen = MODES[op]
    out = [f"cyc += {cyc};"]
    if mode == "imm":
        val = b1
    elif mode in ("imp", "acc", "rel", "ind"):
        val = None
    else:
        out.append(addr_expr(mode, b1, b2, pen if mn in READS else 0))
        val = "rd(a)" if mode not in ("zp", "zpx", "zpy") or mn in ("NOPR",) else "zrd(a)"
        if mode in ("izx", "izy", "abs", "abx", "aby"):
            val = "rd(a)"
    if mn == "LDA": out.append(f"A = {val}; SETNZ(A);")
    elif mn == "LDX": out.append(f"X = {val}; SETNZ(X);")
    elif mn == "LDY": out.append(f"Y = {val}; SETNZ(Y);")
    elif mn == "STA": out.append("WR(a, A);")
    elif mn == "STX": out.append("WR(a, X);")
    elif mn == "STY": out.append("WR(a, Y);")
    elif mn == "ORA": out.append(f"A |= {val}; SETNZ(A);")
    elif mn == "AND": out.append(f"A &= {val}; SETNZ(A);")
    elif mn == "EOR": out.append(f"A ^= {val}; SETNZ(A);")
    elif mn == "ADC": out.append(f"op_adc({val});")
    elif mn == "SBC": out.append(f"op_adc((uint8_t)~{val});")
    elif mn == "CMP": out.append(f"op_cmp(A, {val});")
    elif mn == "CPX": out.append(f"op_cmp(X, {val});")
    elif mn == "CPY": out.append(f"op_cmp(Y, {val});")
    elif mn == "BIT": out.append(f"{{ uint8_t v = {val}; P = (P & ~(FN | FV | FZ)) | (v & (FN | FV)) | ((A & v) ? 0 : FZ); }}")
    elif mn == "NOPR": out.append(f"(void){val};")
    elif mn in RMW:
        f = {"ASL": "op_asl", "LSR": "op_lsr", "ROL": "op_rol", "ROR": "op_ror", "INC": "op_inc", "DEC": "op_dec"}[mn]
        if mode == "acc":
            out.append(f"A = {f}(A);")
        else:
            out.append(f"{{ uint8_t v = rd(a); WR(a, v); v = {f}(v); WR(a, v); }}")
    elif mn == "CLC": out.append("P &= ~FC;")
    elif mn == "SEC": out.append("P |= FC;")
    elif mn == "CLI": out.append("P &= ~FI;")
    elif mn == "SEI": out.append("P |= FI;")
    elif mn == "CLV": out.append("P &= ~FV;")
    elif mn == "CLD": out.append("P &= ~FD;")
    elif mn == "SED": out.append("P |= FD;")
    elif mn == "TAX": out.append("X = A; SETNZ(X);")
    elif mn == "TAY": out.append("Y = A; SETNZ(Y);")
    elif mn == "TXA": out.append("A = X; SETNZ(A);")
    elif mn == "TYA": out.append("A = Y; SETNZ(A);")
    elif mn == "TSX": out.append("X = S; SETNZ(X);")
    elif mn == "TXS": out.append("S = X;")
    elif mn == "INX": out.append("X++; SETNZ(X);")
    elif mn == "INY": out.append("Y++; SETNZ(Y);")
    elif mn == "DEX": out.append("X--; SETNZ(X);")
    elif mn == "DEY": out.append("Y--; SETNZ(Y);")
    elif mn == "NOP": pass
    elif mn == "PHA": out.append("PUSH(A);")
    elif mn == "PHP": out.append("PUSH(P | FB | FU);")
    elif mn == "PLA": out.append("A = POP(); SETNZ(A);")
    elif mn == "PLP": out.append("P = (POP() & ~FB) | FU;")
    elif mn == "JMP":
        if mode == "abs":
            out.append(f"PC = {b1} | ({b2} << 8);")
        else:
            out.append(f"{{ uint16_t p = {b1} | ({b2} << 8); PC = rd(p) | (rd((p & 0xFF00) | ((p + 1) & 0xFF)) << 8); }}")
    elif mn == "JSR":
        out.append(f"{{ uint16_t r = ({pcn}) - 1; PUSH(r >> 8); PUSH(r & 0xFF); PC = {b1} | ({b2} << 8); }}")
    elif mn == "RTS":
        out.append("{ uint16_t lo = POP(); uint16_t hi = POP(); PC = ((hi << 8) | lo) + 1; }")
    elif mn == "RTI":
        out.append("{ P = (POP() & ~FB) | FU; uint16_t lo = POP(); uint16_t hi = POP(); PC = (hi << 8) | lo; }")
    elif mn == "BRK":
        out.append(f"{{ uint16_t r = ({pcn}) + 1; PUSH(r >> 8); PUSH(r & 0xFF); PUSH(P | FB | FU); P |= FI; PC = rd(0xFFFE) | (rd(0xFFFF) << 8); }}")
    elif mn in BRANCH_COND:
        out.append(f"if ({BRANCH_COND[mn]}) {{ uint16_t t = ({pcn}) + (int8_t){b1}; cyc += 1 + ((((t) ^ ({pcn})) & 0xFF00) ? 1 : 0); PC = t; }} else PC = {pcn};")
    else:
        raise ValueError(mn)
    return " ".join(out)


def gen_interpreter():
    """C function cpu_step(): fetch-decode-execute one instruction."""
    lines = ["void cpu_step(void) {", "    uint16_t pc0 = PC; uint8_t op = rd(pc0);",
             "    uint8_t b1 = rd(pc0 + 1), b2 = rd(pc0 + 2); (void)b1; (void)b2;",
             "    switch (op) {"]
    for op in range(256):
        if op not in MODES:
            continue
        mn, mode, _, _ = MODES[op]
        n = SIZE[mode]
        code = emit(op, "b1", "b2", f"(uint16_t)(pc0 + {n})")
        tail = "" if mn in ENDS or mn in BRANCH_COND else f" PC = pc0 + {n};"
        lines.append(f"    case 0x{op:02X}: {{ {code}{tail} }} break;")
    lines.append("    default: cpu_jam(op); break;")
    lines.append("    }")
    lines.append("}")
    return "\n".join(lines)


if __name__ == "__main__":
    import sys
    open(sys.argv[1], "w").write("/* generated by ops6502.py */\n" + gen_interpreter() + "\n")
