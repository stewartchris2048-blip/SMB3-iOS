"""Compare our core (frames + RAM per frame) with the cynes reference emulator."""
import sys, numpy as np, cynes
from cynes import NES
rom, frames, inp, ours = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
I = open(inp, "rb").read()
O = open(ours, "rb").read()
FS = 240 * 256 + 2048
# our bit order: A B Select Start Up Down Left Right (bit0..7) -> cynes constants
M = [cynes.NES_INPUT_A, cynes.NES_INPUT_B, cynes.NES_INPUT_SELECT, cynes.NES_INPUT_START,
     cynes.NES_INPUT_UP, cynes.NES_INPUT_DOWN, cynes.NES_INPUT_LEFT, cynes.NES_INPUT_RIGHT]
nes = NES(rom)
pal = {}
first_frame_bad = first_ram_bad = None
for k in range(frames):
    b = I[2 * k] if 2 * k < len(I) else 0
    c = 0
    for i in range(8):
        if b >> i & 1: c |= M[i]
    nes.controller = c
    ref = nes.step()
    blk = O[k * FS:(k + 1) * FS]
    idx = np.frombuffer(blk[:240 * 256], dtype=np.uint8).reshape(240, 256)
    oram = blk[240 * 256:]
    rram = bytes(nes[a] for a in range(2048))
    if first_ram_bad is None and oram != rram:
        diff = [a for a in range(2048) if oram[a] != rram[a]]
        first_ram_bad = (k, diff[:12], [(hex(a), oram[a], rram[a]) for a in diff[:6]])
    # palette-consistency check of the picture
    bad = 0
    flat_i = idx.reshape(-1); flat_r = ref.reshape(-1, 3)
    for v in np.unique(flat_i):
        cols = np.unique(flat_r[flat_i == v], axis=0)
        if len(cols) != 1: bad += 1
        else:
            t = tuple(cols[0])
            if pal.setdefault(int(v), t) != t: bad += 1
    if bad and first_frame_bad is None: first_frame_bad = k
print("first RAM mismatch:", first_ram_bad)
print("first picture mismatch at frame:", first_frame_bad)
print("palette entries learned:", len(pal))
np.save("/tmp/learned_pal.npy", np.array([pal.get(i, (0, 0, 0)) for i in range(64)], dtype=np.uint8))
