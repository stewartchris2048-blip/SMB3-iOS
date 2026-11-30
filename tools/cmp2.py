import sys, numpy as np, cynes
from cynes import NES
rom, frames, inp, ours = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
I=open(inp,"rb").read(); O=open(ours,"rb").read(); FS=240*256+2048
M=[cynes.NES_INPUT_A,cynes.NES_INPUT_B,cynes.NES_INPUT_SELECT,cynes.NES_INPUT_START,cynes.NES_INPUT_UP,cynes.NES_INPUT_DOWN,cynes.NES_INPUT_LEFT,cynes.NES_INPUT_RIGHT]
nes=NES(rom); refs=[]; ids=[]
votes=np.zeros((64,1<<15),np.int32)
for k in range(frames):
    b=I[2*k] if 2*k<len(I) else 0
    c=0
    for i in range(8):
        if b>>i&1: c|=M[i]
    nes.controller=c; r=nes.step()
    q=((r[...,0].astype(np.int32)>>3)<<10)|((r[...,1].astype(np.int32)>>3)<<5)|(r[...,2].astype(np.int32)>>3)
    idx=np.frombuffer(O[k*FS:k*FS+240*256],dtype=np.uint8).reshape(240,256)&63
    if k%10==0: np.add.at(votes,(idx.ravel(),q.ravel()),1)
    refs.append(q[::1].astype(np.int16)); ids.append(idx.copy())
best=votes.argmax(1)
bad=[]
for k in range(frames):
    n=int((best[ids[k]]!=refs[k]).sum())
    if n: bad.append((k,n))
print("frames with pixel diffs:",len(bad),"of",frames)
print(bad[:40])
import collections
rows=collections.Counter()
for k,n in bad:
    if k<20: continue
    d=(best[ids[k]]!=refs[k])
    rr=tuple(np.nonzero(d.any(1))[0][[0,-1]])
    rows[(rr,n)]+=1
for x,c in rows.most_common(15): print(x,c)
big=[(k,n) for k,n in bad if n>3000]
print("big diffs:",len(big),big[:20])
for sh in (-1,1):
    nb=0
    for k in range(1,frames-1):
        if (best[ids[k]]!=refs[k+sh]).sum(): nb+=1
    print("shift",sh,"frames with diffs",nb)
from PIL import Image
pal=np.load("/tmp/std_pal.npy")
sel=[70]+[k for k,n in bad if 200<n<300][:1]+[k for k,n in bad if n==8][:1]
for k in sel:
    d=(best[ids[k]]!=refs[k])
    a=pal[ids[k]]; m=a.copy(); m[d]=[255,0,255]
    r=refs[k].astype(np.int32); rgb=np.stack([(r>>10&31)<<3,(r>>5&31)<<3,(r&31)<<3],-1).astype(np.uint8)
    Image.fromarray(np.concatenate([a,m,rgb],1)).resize((768*2,480),Image.NEAREST).save(f"/tmp/d_{k}.png")
    print("saved",k)
