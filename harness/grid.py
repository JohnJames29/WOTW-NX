#!/usr/bin/env python3
import sys
from PIL import Image
files=sys.argv[2:]; out=sys.argv[1]
cols=3; w,h=426,240
rows=(len(files)+cols-1)//cols
W=Image.new('RGB',(cols*w,rows*h))
for i,f in enumerate(files):
    W.paste(Image.open(f).resize((w,h)),((i%cols)*w,(i//cols)*h))
W.save(out)
