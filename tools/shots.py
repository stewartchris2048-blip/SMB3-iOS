import sys, numpy as np, cynes
from cynes import NES
from PIL import Image
rom, inp, ours, frames = sys.argv[1], sys.argv[2], sys.argv[3], [int(x) for x in sys.argv[4].split(",")]
I = open(inp, "rb").read(); O = open(ours, "rb").read(); FS = 240*256+2048
M = [cynes.NES_INPUT_A, cynes.NES_INPUT_B, cynes.NES_INPUT_SELECT, cynes.NES_INPUT_START,
     cynes.NES_INPUT_UP, cynes.NES_INPUT_DOWN, cynes.NES_INPUT_LEFT, cynes.NES_INPUT_RIGHT]
nes = NES(rom); pal = np.load("/tmp/std_pal.npy")
# fill unknown palette entries with a standard-ish grey ramp
std = np.array([[(i*4)%256]*3 for i in range(64)],dtype=np.uint8)
for i in []:
    if not pal[i].any() and i not in (0x0f,0x1d,0x0d,0x0e,0x1e,0x1f,0x2e,0x2f,0x3e,0x3f): pal[i]=std[i]
last=max(frames)
for k in range(last+1):
    b = I[2*k] if 2*k < len(I) else 0
    c = 0
    for i in range(8):
        if b>>i&1: c|=M[i]
    nes.controller=c; ref=nes.step()
    if k in frames:
        idx=np.frombuffer(O[k*FS:k*FS+240*256],dtype=np.uint8).reshape(240,256)
        img=np.concatenate([pal[idx&63], np.zeros((240,4,3),np.uint8), ref],axis=1)
        Image.fromarray(img).resize((1040,480),Image.NEAREST).save(f"/tmp/cmp_{k}.png")
