#!/usr/bin/env python3
"""attribute.py <elf-dir> <profdir>: split a harness profile (prof.txt) by origin.

Categories: guest JIT code, call kernels, engine helpers, platform/renderer (main.cpp,
runtime/*), audio, C/C++ runtime, and harness-only (shims, software GPU, virtual clock)."""
import sys, re, bisect, json
B, P = sys.argv[1], sys.argv[2]
sec = []  # (start, end, object)
lines = open(B + '/wotw_harness.map').read().splitlines()
for i, l in enumerate(lines):
    m = re.match(r'\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(\S+\.o)\)?$', l) or re.match(r'\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(\S+\.(?:o|a\(\S+\.o\)))$', l)
    if m and lines[i - 1].strip().startswith('.text'):
        a, n = int(m.group(1), 16), int(m.group(2), 16)
        if n: sec.append((a, a + n, m.group(3)))
    elif m and l.split()[0].startswith('.text') is False and False: pass
# sections whose name and address share a line: " .text.foo  0xADDR 0xSIZE obj"
for l in lines:
    m = re.match(r'\s+\.text\S*\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(\S+)$', l)
    if m:
        a, n = int(m.group(1), 16), int(m.group(2), 16)
        if n: sec.append((a, a + n, m.group(3)))
sec.sort(); starts = [s[0] for s in sec]
addr = {}
for l in open(B + '/syms.txt'):
    p = l.split()
    if len(p) == 3: addr.setdefault(p[2], int(p[0], 16))
def obj(name):
    a = addr.get(name)
    if a is None: return '?'
    k = bisect.bisect_right(starts, a) - 1
    return sec[k][2] if k >= 0 and a < sec[k][1] else '?'
def cat(name, o):
    if name == '[jit-code]': return 'guest-jit'
    if 'X87Kernel_' in name: return 'guest-kernels'
    if 'harness' in name or '/harness__' in o: return 'harness-only'
    if 'runtime__snd' in o: return 'audio'
    if '/engine__' in o or 'softfloat' in o: return 'engine-helpers'
    if '/main.cpp.o' in o or '/runtime__' in o: return 'platform-renderer'
    return 'c-runtime'
tot = {}; frames = 600; total = 0
for l in open(P + '/prof.txt'):
    m = re.match(r'== vcpu 0: (\d+) insns over (\d+) frames', l)
    if m: total = int(m.group(1)); frames = int(m.group(2)); continue
    m = re.match(r'\s+(\d+)\s+[\d.]+%\s+[\d.]+/f\s+(\S+)', l)
    if m:
        n, name = int(m.group(1)), m.group(2)
        c = cat(name, obj(name)); tot[c] = tot.get(c, 0) + n
listed = sum(tot.values()); tot['unlisted'] = total - listed
out = {k: round(v / frames / 1e6, 3) for k, v in sorted(tot.items())}
out['total'] = round(total / frames / 1e6, 3)
print(json.dumps(out))
