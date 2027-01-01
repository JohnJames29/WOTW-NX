#!/usr/bin/env python3
"""Fixture for the FAST FINISH watch scenarios (t95_ff_watch*.txt).
Copies the v0.91 'teamplayoff' fixture (League, TEAM type, 8 CPU participants, playoff pending)
and switches its CPU VS CPU MATCHES setting to WATCH (TOR2 settings byte 8), re-hashing the file.
usage: mkfix_teamwatch.py FIXTURES_DIR  (creates FIXTURES_DIR/qf_teamwatch)"""
import shutil, struct, sys, os
root = sys.argv[1]; src = os.path.join(root, 'teamplayoff'); dst = os.path.join(root, 'qf_teamwatch')
shutil.rmtree(dst, ignore_errors=True); shutil.copytree(src, dst)
p = os.path.join(dst, '_PROFILES', 'slot1', 'tournament.dat'); d = bytearray(open(p, 'rb').read())
def fnv(b):
    h = 2166136261
    for x in b: h = ((h ^ x) * 16777619) & 0xffffffff
    return h
assert d[:4] == b'TOR2' and struct.unpack('<I', d[-4:])[0] == fnv(d[:-4])
d[6 + 8] = 1
d[-4:] = struct.pack('<I', fnv(d[:-4])); open(p, 'wb').write(d); print('created', dst)
