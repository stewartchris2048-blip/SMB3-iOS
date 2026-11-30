import random, sys
seed=int(sys.argv[1]); n=int(sys.argv[2]); out=sys.argv[3]
r=random.Random(seed); s=bytearray(); k=0
def put(b,c):
    global k
    for _ in range(c):
        s.extend([b, r.choice([0,0,0,r.randrange(256)])]); k+=1
put(0,400); put(8,6); put(0,110)
if r.random()<0.3: put(4,6); put(0,30)      # select 2 player sometimes
put(8,6); put(0,500)
while k<n:
    m=r.random()
    if m<0.55:   # run right, jump
        b=0x82 if r.random()<0.8 else 0x80
        put(b|(1 if r.random()<0.5 else 0), r.randrange(5,40))
    elif m<0.65: put(r.choice([0x10,0x20,0x40,0x80]), r.randrange(10,40))   # map moves
    elif m<0.72: put(1, 6); put(0, r.randrange(5,30))
    elif m<0.76: put(8, 6); put(0, r.randrange(20,90)); 
    elif m<0.80: put(0x40|2|(1 if r.random()<0.5 else 0), r.randrange(5,30))
    elif m<0.84: put(0x20, r.randrange(5,30))
    elif m<0.88: put(r.randrange(256)&~0x0C, r.randrange(3,20))
    else: put(0, r.randrange(5,60))
open(out,"wb").write(bytes(s[:2*n]))
