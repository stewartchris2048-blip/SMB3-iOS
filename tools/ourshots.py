import sys, numpy as np
from PIL import Image
O=open(sys.argv[1],"rb").read(); FS=240*256+2048; pal=np.load("/tmp/std_pal.npy")
fr=[int(x) for x in sys.argv[2].split(",")]
ims=[pal[np.frombuffer(O[k*FS:k*FS+240*256],dtype=np.uint8).reshape(240,256)&63] for k in fr]
Image.fromarray(np.concatenate(ims,axis=1)).save(sys.argv[3])
