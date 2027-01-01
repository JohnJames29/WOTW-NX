#!/usr/bin/env python3
"""mkach.py SRC_FIXTURE DST_FIXTURE id1,id2,...: copy a fixture and give its profile 1 an
achievements.dat (WAC1, FNV-1a 64 over bytes 0..23) with those achievement numbers (1-based)."""
import sys,shutil,struct,os
src,dst,ids=sys.argv[1],sys.argv[2],[int(x) for x in sys.argv[3].split(',') if x]
shutil.rmtree(dst,ignore_errors=True); shutil.copytree(src,dst)
bits=0
for i in ids: bits|=1<<(i-1)
b=bytearray(32); b[0:4]=b'WAC1'; b[4]=1; b[5]=55; b[8:16]=struct.pack('<Q',bits)
h=1469598103934665603
for c in b[:24]: h^=c; h=(h*1099511628211)&0xFFFFFFFFFFFFFFFF
b[24:32]=struct.pack('<Q',h)
open(os.path.join(dst,'_PROFILES','slot1','achievements.dat'),'wb').write(bytes(b))
print('bits',hex(bits),'count',bin(bits).count('1'))
