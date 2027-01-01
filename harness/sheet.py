#!/usr/bin/env python3
# sheet.py <rundir> <out.png> [names...]: 2-column contact sheet of captures (default: all, script order)
import sys,os,re
from PIL import Image
d=sys.argv[1]; out=sys.argv[2]; names=sys.argv[3:]
if not names:
    names=[l.split()[2] for l in open(os.path.join(d,'script.txt')) if ' CAPTURE ' in l]
ims=[(n,Image.open(os.path.join(d,n+'.ppm'))) for n in names if os.path.exists(os.path.join(d,n+'.ppm'))]
W,H=640,360
sheet=Image.new('RGB',(W*2,H*((len(ims)+1)//2)))
from PIL import ImageDraw
dr=ImageDraw.Draw(sheet)
for i,(n,im) in enumerate(ims):
    x,y=(i%2)*W,(i//2)*H; sheet.paste(im.resize((W,H)),(x,y)); dr.text((x+4,y+4),n,fill=(255,255,0))
sheet.save(out); print(len(ims),'images')
