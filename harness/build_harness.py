#!/usr/bin/env python3
"""Build the WOTW-NX deterministic harness: the production runtime and engine,
compiled with the same devkitA64 compiler and flags as the Switch NRO, linked
against newlib plus small Linux/libnx/GL shims, for qemu-aarch64 user mode.

The original game executable and assets are never embedded. The generated native
regions (game-derived) must already exist locally (tools/prepare_native.py)."""
import argparse, concurrent.futures, os, shutil, subprocess, sys, hashlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HARNESS = ROOT / 'harness'


def prepare_includes(dkp: Path, out: Path):
    """Copy libnx headers and replace the hardware counter with virtual time."""
    inc = out / 'include'
    stamp = inc / '.stamp'
    if stamp.exists():
        return inc
    if inc.exists():
        shutil.rmtree(inc)
    shutil.copytree(dkp / 'libnx/include', inc)
    counter = inc / 'switch/arm/counter.h'
    counter.write_text('''#pragma once
#include "../types.h"
#ifdef __cplusplus
extern "C" {
#endif
u64 __harness_tick(void);
#ifdef __cplusplus
}
#endif
/// Harness: deterministic virtual system tick (19.2 MHz).
static inline u64 armGetSystemTick(void) { return __harness_tick(); }
static inline u64 armGetSystemTickFreq(void) { return 19200000ull; }
static inline u64 armNsToTicks(u64 ns) { return (ns * 12) / 625; }
static inline u64 armTicksToNs(u64 tick) { return (tick * 625) / 12; }
''')
    stamp.write_text('ok')
    return inc


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--devkitpro', type=Path, default=Path(os.environ.get('DEVKITPRO', '/opt/devkitpro')))
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--source', type=Path, default=ROOT / 'source')
    p.add_argument('--jobs', type=int, default=2)
    p.add_argument('--extra', action='append', default=[], help='extra compiler flag')
    p.add_argument('--real-deko3d', action='store_true',
                   help='validation build: link the real deko3d DEBUG library (no rendering) instead of the software GPU')
    a = p.parse_args()
    dkp = a.devkitpro.resolve(); out = a.out.resolve(); src = a.source.resolve()
    out.mkdir(parents=True, exist_ok=True)
    inc = prepare_includes(dkp, out)
    bindir = dkp / 'devkitA64/bin'
    cc = str(bindir / 'aarch64-none-elf-gcc'); cxx = str(bindir / 'aarch64-none-elf-g++')
    common = ['-g', '-Wall', '-O3', '-fomit-frame-pointer', '-ffunction-sections', '-fdata-sections',
              '-march=armv8-a+crc+crypto', '-mtune=cortex-a57', '-mtp=soft', '-fPIE',
              '-D_GNU_SOURCE=1', '-D__SWITCH__', '-DTJ_SWITCH_TRANSLATED', '-DTJ_HARNESS=1',
              '-DSOFTFLOAT_FAST_INT64', '-DLITTLEENDIAN=1',
              '-DTJ_SWITCH_CONTROLS=1',
              '-I' + str(src), '-I' + str(src / 'softfloat'), '-I' + str(inc),
              '-I' + str(dkp / 'portlibs/switch/include'), '-I' + str(HARNESS)] + a.extra
    folders = ['', 'engine', 'softfloat', 'runtime/assets', 'runtime/platform', 'runtime/snd', 'runtime/render', 'runtime/gfx']
    sources = [f for suffix in ('.cpp', '.c', '.s') for folder in folders
               for f in sorted((src / folder).glob('*' + suffix)) if (src / folder).is_dir()]
    sources += [HARNESS / 'nx_shim.cpp', HARNESS / 'gl_shim.cpp', HARNESS / ('nv_shim.cpp' if a.real_deko3d else 'dk_shim.cpp'),
                HARNESS / 'newlib_glue.c', HARNESS / 'crt0.S']
    objdir = out / 'obj'; objdir.mkdir(exist_ok=True)
    # Any header/.inc or #included .cpp change invalidates every object (simple and safe).
    gh = hashlib.sha256()
    for f in sorted(list(src.rglob('*.h')) + list(src.rglob('*.inc')) + list(src.rglob('*.hpp')) +
                    list((src / 'engine/jit').glob('*.cpp')) + list(HARNESS.glob('*.h')) + list(HARNESS.glob('*.ld'))):
        gh.update(str(f).encode()); gh.update(f.read_bytes())
    globalKey = gh.hexdigest()
    globalKey += hashlib.sha256((ROOT/'assets/startup/startup.bin').read_bytes()).hexdigest()

    def compile_one(f: Path):
        rel = f.relative_to(src) if src in f.parents else Path('harness') / f.name
        obj = objdir / (str(rel).replace('/', '__') + '.o')
        flags = list(common)
        if f.suffix == '.cpp':
            flags += ['-std=gnu++17', '-fno-rtti', '-fno-exceptions']
            if f.name == 'main.cpp':
                flags += ['-Dmain=game_main']
        elif f.suffix == '.c':
            flags += ['-DINLINE_LEVEL=5', '-DSOFTFLOAT_FAST_DIV32TO16', '-DSOFTFLOAT_FAST_DIV64TO32']
        elif f.suffix == '.s':
            flags += ['-Wa,-I'+str(ROOT)]
        tool = cxx if f.suffix == '.cpp' else cc
        # Skip up-to-date objects (content of source and flags).
        key = hashlib.sha256((' '.join(flags) + str(f) + globalKey).encode() + f.read_bytes()).hexdigest()
        stamp = obj.with_suffix('.key')
        if obj.exists() and stamp.exists() and stamp.read_text() == key and f.name not in ('main.cpp',):
            return obj
        cmd = [tool, *flags, '-c', str(f), '-o', str(obj)]
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode:
            raise RuntimeError(f'{f}\n{r.stdout}{r.stderr}')
        stamp.write_text(key)
        return obj

    with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as pool:
        objects = list(pool.map(compile_one, sources))
    elf = out / 'wotw_harness.elf'
    link = [cxx, '-nostartfiles', '-static', '-no-pie', '-T', str(HARNESS / 'harness.ld'),
            '-march=armv8-a+crc+crypto', '-mtp=soft', '-Wl,--gc-sections', '-Wl,-Map,' + str(out / 'wotw_harness.map'),
            *map(str, objects), *([str(dkp / 'libnx/lib/libdeko3dd.a')] if a.real_deko3d else []),
            '-Wl,--start-group', '-lstdc++', '-lsysbase', '-lc', '-lm', '-lgcc', '-Wl,--end-group',
            '-o', str(elf)]
    r = subprocess.run(link, capture_output=True, text=True)
    if r.returncode:
        print(r.stdout + r.stderr); sys.exit(1)
    if a.real_deko3d:
        # qemu user mode only exposes the virtual counter: the prebuilt deko3d library's
        # inlined armGetSystemTick (mrs xN, cntpct_el0) becomes mrs xN, cntvct_el0.
        import struct
        b = bytearray(elf.read_bytes()); phoff = struct.unpack_from('<Q', b, 0x20)[0]; n = struct.unpack_from('<H', b, 0x38)[0]
        patched = 0
        for i in range(n):
            ptype, flags, off, va, pa, fsz, msz, al = struct.unpack_from('<IIQQQQQQ', b, phoff + i * 56)
            if ptype != 1 or not (flags & 1): continue
            for o in range(off, off + fsz - 3, 4):
                w = struct.unpack_from('<I', b, o)[0]
                if (w & 0xFFFFFFE0) == 0xD53BE020: struct.pack_into('<I', b, o, (w & ~0xE0) | 0x40); patched += 1
        elf.write_bytes(bytes(b)); print('cntpct_el0 reads redirected to cntvct_el0:', patched)
    print('harness', elf, elf.stat().st_size)


if __name__ == '__main__':
    main()
