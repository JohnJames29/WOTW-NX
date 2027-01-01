#!/usr/bin/env python3
import sys
a=[l.split() for l in open(sys.argv[1])]; b=[l.split() for l in open(sys.argv[2])]
n=min(len(a),len(b)); first=None; diff=0
for i in range(n):
    if a[i][1]!=b[i][1]:
        diff+=1
        if first is None: first=i
print('frames compared %d (a=%d b=%d) differing=%d first_diff_frame=%s'%(n,len(a),len(b),diff,a[first][0] if first is not None else '-'))
