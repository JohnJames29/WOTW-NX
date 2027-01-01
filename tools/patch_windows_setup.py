#!/usr/bin/env python3
"""Update the released Windows setup (Setup-WOTW.exe) for a new runtime without a Windows
compiler: the installer program itself is unchanged (the v0.81 build of
tools/windows_setup, whose sources are identical apart from the runtime table); only
its data is replaced:

  * the embedded payload (RCDATA 201 runtime NRO, 202 wotw.ini, 203 INSTALL.md),
  * the three payload SHA-256 constants the installer checks it against,
  * three retired development entries of the runtime table (RUNTIME_PROFILES in
    runtime_controls.h: size, PlayStation/Switch program SHA-256, face-button patches)
    with the current releases, so the installer accepts the new runtime and upgrades
    existing v0.90 / v0.91 installations,
  * the version resource (FILEVERSION / PRODUCTVERSION and their strings).

The .rsrc section is rebuilt in place (same RVA) and .reloc, the last section, moves
behind it; its content (fixups inside .text/.rdata/.data) is unchanged. Every other
byte of the program sections is verified identical to the base executable.
"""
import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / 'tools'))

RETIRED = ['94cc8cc178a0f2bb6f315314683fd162f198a845b51f9f6394f5424cdf089c8a',   # v081-corrective (development)
           '3756ef7abed932b1921e404ed283b78e6f6a4aa49da60a7f39925cafbdc48725',   # v081-corrective (development)
           'bcfb7df5e611fa14fa0a3a761a2f042b0f4f0cf8540d21a172662c843231fc1e']   # v081-corrective (development)
BASE_SHA = '9cb6bee53ac1551ba52b0e30e737f21caadc401bbbb58055e06d805b396bfeb2'      # released v0.81 Setup-WOTW.exe
ENTRY = 88  # size_t size; const char *ps2Sha, *switchSha; FacePatch patches[4] (size_t offset; u32 ps2, nintendo)


def sha(b):
    return hashlib.sha256(b).hexdigest()


class PE:
    def __init__(self, data):
        self.d = bytearray(data)
        d = self.d
        if d[:2] != b'MZ':
            raise ValueError('not an MZ executable')
        self.pe = struct.unpack_from('<I', d, 0x3c)[0]
        if d[self.pe:self.pe + 4] != b'PE\0\0' or struct.unpack_from('<H', d, self.pe + 4)[0] != 0x8664:
            raise ValueError('not a PE32+ x64 executable')
        self.nsec = struct.unpack_from('<H', d, self.pe + 6)[0]
        self.oh = self.pe + 24
        if struct.unpack_from('<H', d, self.oh)[0] != 0x20B:
            raise ValueError('not PE32+')
        self.base = struct.unpack_from('<Q', d, self.oh + 24)[0]
        self.salign, self.falign = struct.unpack_from('<II', d, self.oh + 32)
        self.st = self.oh + struct.unpack_from('<H', d, self.pe + 20)[0]

    def sections(self):
        out = []
        for i in range(self.nsec):
            o = self.st + 40 * i
            name, vs, va, rs, ra = struct.unpack_from('<8sIIII', self.d, o)
            out.append({'i': i, 'hdr': o, 'name': name.rstrip(b'\0').decode(), 'vs': vs, 'va': va, 'rs': rs, 'ra': ra})
        return out

    def section(self, name):
        return next(s for s in self.sections() if s['name'] == name)

    def datadir(self, i):
        return struct.unpack_from('<II', self.d, self.oh + 112 + 8 * i)

    def set_datadir(self, i, rva, size):
        struct.pack_into('<II', self.d, self.oh + 112 + 8 * i, rva, size)

    def off(self, rva):
        for s in self.sections():
            if s['va'] <= rva < s['va'] + max(s['vs'], s['rs']):
                return s['ra'] + rva - s['va']
        raise ValueError('rva %x outside sections' % rva)

    def cstr(self, va):
        o = self.off(va - self.base)
        return bytes(self.d[o:self.d.index(0, o)])


# ---------------------------------------------------------------- resources
def parse_resources(pe):
    rs = pe.section('.rsrc')
    rva, size = pe.datadir(2)
    if rva != rs['va']:
        raise ValueError('resource directory is not at the start of .rsrc')
    sec = bytes(pe.d[rs['ra']:rs['ra'] + rs['rs']])

    def name_of(raw):
        if raw & 0x80000000:
            o = raw & 0x7FFFFFFF
            n = struct.unpack_from('<H', sec, o)[0]
            return sec[o + 2:o + 2 + 2 * n].decode('utf-16-le')
        return raw

    def walk(o, depth):
        named, ids = struct.unpack_from('<HH', sec, o + 12)
        head = sec[o:o + 12]
        items = []
        for k in range(named + ids):
            raw, target = struct.unpack_from('<II', sec, o + 16 + 8 * k)
            key = name_of(raw)
            if target & 0x80000000:
                items.append((key, walk(target & 0x7FFFFFFF, depth + 1)))
            else:
                drva, dsize, cp, res = struct.unpack_from('<IIII', sec, target)
                items.append((key, {'data': bytes(pe.d[pe.off(drva):pe.off(drva) + dsize]), 'codepage': cp}))
        return {'head': head, 'items': items}
    return walk(0, 0)


def build_resources(tree, va):
    # Layout: all directory tables (breadth-first), then name strings, then data
    # entries, then data (8-byte aligned) - the conventional order.
    # directories in breadth-first order
    order = [tree]
    i = 0
    while i < len(order):
        for key, child in order[i]['items']:
            if 'items' in child:
                order.append(child)
        i += 1
    dirs = order
    leaves = [c for n in dirs for k, c in n['items'] if 'items' not in c]
    names = []
    for n in dirs:
        for k, c in n['items']:
            if isinstance(k, str) and k not in names:
                names.append(k)
    dir_off, at = {}, 0
    for n in dirs:
        dir_off[id(n)] = at
        at += 16 + 8 * len(n['items'])
    name_off = {}
    for s in names:
        name_off[s] = at
        at += 2 + 2 * len(s)
    at = (at + 3) & ~3
    leaf_off = {}
    for leaf in leaves:
        leaf_off[id(leaf)] = at
        at += 16
    data_off = {}
    for leaf in leaves:
        at = (at + 7) & ~7
        data_off[id(leaf)] = at
        at += len(leaf['data'])
    out = bytearray(at)
    for n in dirs:
        o = dir_off[id(n)]
        named = [(k, c) for k, c in n['items'] if isinstance(k, str)]
        ids = [(k, c) for k, c in n['items'] if not isinstance(k, str)]
        # entries: named first (sorted case-insensitively), then ids ascending
        named.sort(key=lambda kc: kc[0].upper())
        ids.sort(key=lambda kc: kc[0])
        out[o:o + 12] = n['head']
        struct.pack_into('<HH', out, o + 12, len(named), len(ids))
        for k, (key, child) in enumerate(named + ids):
            raw = (0x80000000 | name_off[key]) if isinstance(key, str) else key
            target = (0x80000000 | dir_off[id(child)]) if 'items' in child else leaf_off[id(child)]
            struct.pack_into('<II', out, o + 16 + 8 * k, raw, target)
    for s in names:
        o = name_off[s]
        struct.pack_into('<H', out, o, len(s))
        out[o + 2:o + 2 + 2 * len(s)] = s.encode('utf-16-le')
    for leaf in leaves:
        struct.pack_into('<IIII', out, leaf_off[id(leaf)], va + data_off[id(leaf)], len(leaf['data']), leaf['codepage'], 0)
        out[data_off[id(leaf)]:data_off[id(leaf)] + len(leaf['data'])] = leaf['data']
    return bytes(out)


def find(tree, *path):
    node = tree
    for key in path:
        node = next(c for k, c in node['items'] if k == key)
    return node


def leaves_of(node):
    return [c for k, c in node['items'] if 'items' not in c]


def patch_version(blob, old, new):
    sig = blob.find(struct.pack('<I', 0xFEEF04BD))
    if sig < 0:
        raise ValueError('VS_FIXEDFILEINFO not found')
    b = bytearray(blob)
    om, on = (int(x) for x in old.split('.')[:2]), None
    o_major, o_minor = (int(x) for x in old.split('.')[:2])
    n_major, n_minor = (int(x) for x in new.split('.')[:2])
    for field in (8, 16):          # dwFileVersionMS, dwProductVersionMS
        if struct.unpack_from('<I', b, sig + field)[0] != (o_major << 16 | o_minor):
            raise ValueError('unexpected fixed version')
        struct.pack_into('<I', b, sig + field, n_major << 16 | n_minor)
    o16, n16 = old.encode('utf-16-le'), new.encode('utf-16-le')
    if len(o16) != len(n16) or bytes(b).count(o16) != 2:
        raise ValueError('version strings not as expected')
    return bytes(b).replace(o16, n16)


# ---------------------------------------------------------------- main
def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--base', type=Path, required=True, help='released v0.81 Setup-WOTW.exe')
    p.add_argument('--runtime', type=Path, required=True, help='new wotw_nx.nro (registered as the first runtime profile)')
    p.add_argument('--version', default='0.94.1')
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--report', type=Path)
    a = p.parse_args()
    from runtime_controls import mapped_runtime, PROFILES
    import update_launcher
    base = a.base.read_bytes()
    if sha(base) != BASE_SHA:
        raise SystemExit('base executable is not the released v0.81 Setup-WOTW.exe')
    pe = PE(base)
    tree = parse_resources(pe)
    rc = find(tree, 10)  # RT_RCDATA
    old_payload = {i: leaves_of(find(rc, i))[0]['data'] for i in (201, 202, 203)}

    # new payload, exactly as tools/build_windows_setup.py composes it
    update_launcher.VERSION = a.version
    update_launcher.WORKING_PROGRAM_SHA = PROFILES[0]['ps2_sha']
    runtime, _ = update_launcher.customize(mapped_runtime(a.runtime.read_bytes(), 'ps2'),
                                           (ROOT / 'assets/public_icon.jpg').read_bytes(), True)
    payload = {201: runtime, 202: (ROOT / 'wotw.ini').read_bytes(), 203: (ROOT / 'INSTALL.md').read_bytes()}

    d = pe.d
    # payload checksums
    for i in (201, 202, 203):
        o, n = sha(old_payload[i]).encode(), sha(payload[i]).encode()
        if bytes(d).count(o) != 1:
            raise SystemExit('payload checksum %d not found exactly once' % i)
        at = bytes(d).index(o)
        d[at:at + 64] = n
    # runtime table: entries are found by their PlayStation program checksum
    rd = pe.section('.rdata')
    entries = []
    for o in range(rd['ra'], rd['ra'] + rd['rs'] - ENTRY, 8):
        size, p1, p2 = struct.unpack_from('<QQQ', d, o)
        if not (7_000_000 < size < 9_000_000 and pe.base < p1 < pe.base + 0x10000000 and pe.base < p2 < pe.base + 0x10000000):
            continue
        try:
            s1, s2 = pe.cstr(p1), pe.cstr(p2)
        except Exception:
            continue
        if len(s1) == 64 and len(s2) == 64:
            entries.append((o, s1.decode(), p1, p2))
    if len(entries) != 18:
        raise SystemExit('expected the 18-entry v0.81 runtime table, found %d' % len(entries))
    wanted = [q for q in PROFILES if q['name'].startswith(('v092', 'v091', 'v090'))]
    if len(wanted) != 3 or PROFILES[0] is not wanted[0]:
        raise SystemExit('assets/runtime_profiles.json must start with the v0.92, v0.91 and v0.90 profiles')
    replaced = []
    for retired, new in zip(RETIRED, wanted):
        o, s1, p1, p2 = next(e for e in entries if e[1] == retired)
        struct.pack_into('<Q', d, o, new['size'])
        for ptr, text in ((p1, new['ps2_sha']), (p2, new['switch_sha'])):
            so = pe.off(ptr - pe.base)
            d[so:so + 64] = text.encode()
        for k, (off, ps2, sw) in enumerate(new['patches']):
            struct.pack_into('<QII', d, o + 24 + 16 * k, off, ps2, sw)
        replaced.append({'retired_ps2_sha256': retired, 'now': new['name'], 'size': new['size']})

    # resources: payload and version
    for i in (201, 202, 203):
        leaves_of(find(rc, i))[0]['data'] = payload[i]
    ver = leaves_of(find(find(tree, 16), 1))[0]
    ver['data'] = patch_version(ver['data'], '0.81.0', a.version)
    rsrc = pe.section('.rsrc')
    blob = build_resources(tree, rsrc['va'])
    reloc = pe.section('.reloc')
    if reloc['i'] != pe.nsec - 1 or rsrc['i'] != pe.nsec - 2:
        raise SystemExit('unexpected section order')
    reloc_raw = bytes(d[reloc['ra']:reloc['ra'] + reloc['rs']])
    falign = lambda n: (n + pe.falign - 1) & ~(pe.falign - 1)
    salign = lambda n: (n + pe.salign - 1) & ~(pe.salign - 1)
    rs_raw = falign(len(blob))
    new_reloc_va = salign(rsrc['va'] + len(blob))
    new_reloc_ra = rsrc['ra'] + rs_raw
    out = bytearray(d[:rsrc['ra']]) + blob + bytes(rs_raw - len(blob)) + reloc_raw
    struct.pack_into('<II', out, rsrc['hdr'] + 8, len(blob), rsrc['va'])
    struct.pack_into('<II', out, rsrc['hdr'] + 16, rs_raw, rsrc['ra'])
    struct.pack_into('<II', out, reloc['hdr'] + 8, reloc['vs'], new_reloc_va)
    struct.pack_into('<II', out, reloc['hdr'] + 16, reloc['rs'], new_reloc_ra)
    out_pe = PE(bytes(out))
    out_pe.d = out
    out_pe.set_datadir(2, rsrc['va'], len(blob))
    rv, rsz = PE(base).datadir(5)
    if rv != reloc['va']:
        raise SystemExit('relocation directory not at .reloc start')
    out_pe.set_datadir(5, new_reloc_va, rsz)
    struct.pack_into('<I', out, pe.oh + 56, salign(new_reloc_va + reloc['vs']))   # SizeOfImage
    init = struct.unpack_from('<I', base, pe.oh + 8)[0] + salign(len(blob)) - salign(rsrc['vs'])
    struct.pack_into('<I', out, pe.oh + 8, init)                                    # SizeOfInitializedData (grows with .rsrc)
    struct.pack_into('<I', out, pe.oh + 64, 0)                                      # CheckSum (not used for applications)
    a.output.write_bytes(out)

    # ---- verification: re-parse and check everything that changed and everything that did not
    v = PE(out)
    vt = parse_resources(v)
    for i in (201, 202, 203):
        got = leaves_of(find(find(vt, 10), i))[0]['data']
        assert got == payload[i], 'payload %d' % i
        assert bytes(out).count(sha(got).encode()) == 1
    for s0, s1 in zip(PE(base).sections(), v.sections()):
        if s0['name'] in ('.rsrc',):
            continue
        a0 = base[s0['ra']:s0['ra'] + s0['rs']]
        a1 = bytes(out[s1['ra']:s1['ra'] + s1['rs']])
        if s0['name'] == '.rdata':
            diff = [k for k in range(len(a0)) if a0[k] != a1[k]]
            allowed = set()
            for i in (201, 202, 203):
                at = bytes(out).index(sha(payload[i]).encode()) - s1['ra']
                allowed.update(range(at, at + 64))
            for retired in RETIRED:
                o = next(e for e in entries if e[1] == retired)[0]
                allowed.update(range(o - s1['ra'], o - s1['ra'] + ENTRY))
                for ptr in struct.unpack_from('<QQ', out, o + 8):
                    so = v.off(ptr - v.base) - s1['ra']
                    allowed.update(range(so, so + 64))
            assert set(diff) <= allowed, 'unexpected .rdata change'
        else:
            assert a0 == a1, 'section %s changed' % s0['name']
    # the installer's own runtime check, replicated (runtime_profile in patch_core.cpp)
    table = []
    for o, *_ in entries:
        size, p1, p2 = struct.unpack_from('<QQQ', out, o)
        table.append((size, v.cstr(p1).decode(), v.cstr(p2).decode(), [struct.unpack_from('<QII', out, o + 24 + 16 * k) for k in range(4)]))
    def profile(nro):
        size = struct.unpack_from('<I', nro, 0x18)[0]
        h = sha(nro[:size])
        for t in table:
            if t[0] == size and h in (t[1], t[2]):
                return t, ('ps2' if h == t[1] else 'switch')
        return None, None
    t, style = profile(payload[201])
    assert style == 'ps2', 'embedded runtime is not accepted by the patched table'
    for off, ps2, sw in t[3]:
        assert struct.unpack_from('<I', payload[201], off)[0] == ps2
    sw_nro = bytearray(payload[201])
    for off, ps2, swv in t[3]:
        struct.pack_into('<I', sw_nro, off, swv)
    assert profile(bytes(sw_nro))[1] == 'switch', 'Switch-controls mapping not accepted'
    for q in PROFILES:
        if q['name'].startswith(('v090', 'v091', 'v092', 'v081-audio', 'WOTW-NX-v0.80.0-r28', 'r19')):
            assert any(e[0] == q['size'] and e[1] == q['ps2_sha'] and e[2] == q['switch_sha'] for e in table), q['name']
    report = {'file': a.output.name, 'bytes': len(out), 'sha256': sha(bytes(out)), 'base_sha256': BASE_SHA,
              'version': a.version, 'installer_program': 'v0.81 build of tools/windows_setup (unchanged code)',
              'payload_runtime_sha256': sha(payload[201]), 'payload_settings_sha256': sha(payload[202]),
              'payload_guide_sha256': sha(payload[203]), 'runtime_table': replaced,
              'checks': ['payload resources and checksums re-read', 'all code/data sections identical except the patched constants',
                         'embedded runtime accepted (PlayStation mapping)', 'Switch-controls mapping accepted',
                         'v0.80, v0.81, v0.90, v0.91, v0.92 runtimes recognised for upgrades'],
              'windows_execution_tested': False}
    # keep the installer sources in step with the shipped program: payload checksums and
    # version resource (runtime_controls.h is written by register_runtime.py)
    src = ROOT / 'tools/windows_setup'
    def keep_newlines(path, text):  # the setup sources use CRLF line endings
        nl = '\r\n' if b'\r\n' in path.read_bytes() else '\n'
        with open(path, 'w', newline=nl) as f:
            f.write(text)
    keep_newlines(src / 'installer_payload.h', '// Generated payload checksums; no executable bytes.\n#pragma once\n'
        'inline constexpr const char* BUNDLE_RUNTIME_SHA = "' + sha(payload[201]) + '";\n'
        'inline constexpr const char* BUNDLE_SETTINGS_SHA = "' + sha(payload[202]) + '";\n'
        'inline constexpr const char* BUNDLE_GUIDE_SHA = "' + sha(payload[203]) + '";\n')
    rc_text = (src / 'setup.rc').read_text()
    major, minor, micro = (int(x) for x in a.version.split('.'))
    import re
    rc_text = re.sub(r'(FILEVERSION|PRODUCTVERSION) \d+,\d+,\d+,\d+', lambda m: '%s %d,%d,%d,0' % (m.group(1), major, minor, micro), rc_text)
    rc_text = re.sub(r'(VALUE "(?:FileVersion|ProductVersion)", )"[0-9.]+"', lambda m: '%s"%s"' % (m.group(1), a.version), rc_text)
    keep_newlines(src / 'setup.rc', rc_text)
    if a.report:
        a.report.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
