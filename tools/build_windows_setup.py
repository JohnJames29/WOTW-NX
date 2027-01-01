#!/usr/bin/env python3
"""Cross-compile the standalone native Windows setup; Python is a build tool only."""
import argparse
import hashlib
import json
import struct
import subprocess
import tempfile
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'tools/windows_setup'
sys.path.insert(0, str(ROOT))
from platform_wording import TEXT_REPLACEMENTS
from runtime_controls import mapped_runtime
import update_launcher


def write_source(path, text):
    """Generated installer sources keep the line endings of the checked-in file (CRLF)."""
    newline = '\r\n' if not path.exists() or b'\r\n' in path.read_bytes() else '\n'
    with open(path, 'w', newline=newline) as f:
        f.write(text)


def nacp_version(nro):
    end = struct.unpack_from('<I', nro, 0x18)[0]
    magic, _, _, _, off, size = struct.unpack_from('<4sI4Q', nro, end)
    if magic != b'ASET' or size < 0x3070:
        raise ValueError('The runtime has no launcher metadata.')
    return nro[end + off + 0x3060:end + off + 0x3070].split(b'\0')[0].decode()


def make_assets():
    records = []
    for name, filename in [('BUTX', 'A.dds'), ('BUTC', 'B.dds'), ('BUTS', 'X.dds'),
                           ('BUTT', 'Y.dds'), ('DPAD', 'DPAD.dds')]:
        data = (ROOT / 'assets/switch_controls' / filename).read_bytes()
        if (len(data) != 1472 or data[:4] != b'DDS ' or data[84:88] != b'DXT5'
                or struct.unpack_from('<II', data, 12) != (32, 32)
                or struct.unpack_from('<I', data, 28)[0] != 3):
            raise ValueError('Unexpected control artwork: ' + filename)
        rows = [', '.join('0x%02x' % b for b in data[i:i + 16])
                for i in range(128, len(data), 16)]
        records.append('    {"' + name + '", {{\n        ' + ',\n        '.join(rows) + '\n    }}}')
    header = ('// Generated only from the new public Switch prompt artwork.\n#pragma once\n'
              '#include <array>\n#include <cstdint>\n'
              'struct EmbeddedTexture { const char* name; std::array<std::uint8_t, 1344> pixels; };\n'
              'inline constexpr std::array<EmbeddedTexture, 5> EMBEDDED_TEXTURES = {{\n'
              + ',\n'.join(records) + '\n}};\n')
    write_source(SOURCE / 'prompt_assets.h', header)
    rules = ',\n'.join('    {%d, %d, %s, %s}' % (lang, rec, json.dumps(before.decode('ascii')),
                      json.dumps(after.decode('ascii'))) for lang, rec, before, after in TEXT_REPLACEMENTS)
    write_source(SOURCE / 'platform_text.h', '// Generated from platform_wording.py.\n#pragma once\n'
        'struct PlatformText { unsigned language; int record; const char *before, *after; };\n'
        'inline constexpr PlatformText PLATFORM_TEXT[] = {\n' + rules + '\n};\n')
    manifest = json.loads((ROOT / 'assets/game_manifest.json').read_text())
    entries = manifest['files']
    rows = ',\n'.join('    {%s, %d, %s}' % (json.dumps(e['path']), e['bytes'], json.dumps(e['sha256'])) for e in entries)
    write_source(SOURCE / 'game_manifest.h', '// File paths, sizes and SHA256 digests; no retail asset data.\n#pragma once\n'
        '#include <cstdint>\nstruct GameFile { const char* path; std::uint64_t bytes; const char* sha256; };\n'
        'inline constexpr GameFile GAME_FILES[] = {\n' + rows + '\n};\n')
    variants = json.loads((ROOT / 'assets/retail_variants.json').read_text())['files']
    rows = ',\n'.join('    {%s, %d, %s}' % (json.dumps(e['path']), e['bytes'], json.dumps(e['sha256'])) for e in variants)
    write_source(SOURCE / 'retail_variants.h', '// Generated retail input metadata; no game bytes.\n#pragma once\n'
        'struct RetailVariant { const char *path; unsigned long long bytes; const char *sha256; };\n'
        'inline constexpr RetailVariant RETAIL_VARIANTS[] = {\n' + rows + '\n};\n')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cxx', default='x86_64-w64-mingw32-g++')
    parser.add_argument('--windres', default='x86_64-w64-mingw32-windres')
    parser.add_argument('--output', type=Path, default=ROOT / 'dist/Setup-WOTW.exe')
    parser.add_argument('--assets-only', action='store_true')
    parser.add_argument('--runtime', type=Path, help='Retained working NRO embedded in the standalone EXE.')
    args = parser.parse_args()
    make_assets()
    if args.assets_only:
        return
    if not args.runtime:
        parser.error('--runtime is required for a complete installer.')
    if not (ROOT / 'assets/windows_setup.ico').is_file():
        raise ValueError('assets/windows_setup.ico is required.')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    # Keep build scratch beside the explicitly selected output. This also
    # works when a restricted Windows process cannot write its mapped OS temp.
    temporary_root = args.output.parent.resolve()
    with tempfile.TemporaryDirectory(prefix='wotw-windows-build-', dir=temporary_root) as tmp:
        tmp = Path(tmp).resolve()
        assert tmp.parent == temporary_root
        source_runtime = args.runtime.read_bytes()
        version = nacp_version(source_runtime)
        # The installer embeds the PlayStation-layout mapping (it maps to Switch controls
        # on install). Launcher metadata keeps the build's own version.
        update_launcher.VERSION = version
        update_launcher.WORKING_PROGRAM_SHA = __import__('runtime_controls').PS2_PROGRAM_SHA
        runtime, _ = update_launcher.customize(mapped_runtime(source_runtime, 'ps2'),
                                               (ROOT / 'assets/public_icon.jpg').read_bytes(), True)
        assert nacp_version(runtime) == version
        major, minor, micro = (int(x) for x in version.split('.'))
        rc = (SOURCE / 'setup.rc').read_text()
        import re
        rc = re.sub(r'(FILEVERSION|PRODUCTVERSION) \d+,\d+,\d+,\d+', lambda m: '%s %d,%d,%d,0' % (m.group(1), major, minor, micro), rc)
        rc = re.sub(r'(VALUE "(?:FileVersion|ProductVersion)", )"[0-9.]+"', lambda m: '%s"%s"' % (m.group(1), version), rc)
        write_source(SOURCE / 'setup.rc', rc)
        settings = (ROOT / 'wotw.ini').read_bytes()
        guide = (ROOT / 'INSTALL.md').read_bytes()
        payload = {'runtime.nro': runtime, 'wotw.ini': settings, 'INSTALL.md': guide}
        for name, data in payload.items():
            (tmp / name).write_bytes(data)
        write_source(SOURCE / 'installer_payload.h', '// Generated payload checksums; no executable bytes.\n#pragma once\n'
            'inline constexpr const char* SETUP_VERSION = "' + version + '";\n'
            'inline constexpr const char* BUNDLE_RUNTIME_SHA = "' + hashlib.sha256(runtime).hexdigest() + '";\n'
            'inline constexpr const char* BUNDLE_SETTINGS_SHA = "' + hashlib.sha256(settings).hexdigest() + '";\n'
            'inline constexpr const char* BUNDLE_GUIDE_SHA = "' + hashlib.sha256(guide).hexdigest() + '";\n')
        resources = (SOURCE / 'setup.rc').read_text() + '\n' + '\n'.join(
            '%d RCDATA "%s"' % (i, str(tmp / name).replace('\\', '/'))
            for i, name in enumerate(payload, 201)) + '\n'
        (tmp / 'complete.rc').write_text(resources)
        resource = Path(tmp) / 'setup.res.o'
        subprocess.run([args.windres, '-I', str(SOURCE), str(tmp / 'complete.rc'), '-O', 'coff', '-o', str(resource)],
                       cwd=SOURCE, check=True)
        command = [args.cxx, '-std=c++17', '-O2', '-Wall', '-Wextra', '-static', '-municode', '-mwindows',
                   '-DUNICODE', '-D_UNICODE', '-D_WIN32_WINNT=0x0601',
                   '-Wl,--no-insert-timestamp,--nxcompat,--dynamicbase,--high-entropy-va', '-s',
                   '-ffile-prefix-map=' + str(ROOT) + '=.', '-ffile-prefix-map=' + str(tmp) + '=build',
                   *[str(SOURCE / name) for name in ('patch_core.cpp', 'installer_core.cpp', 'asset_validation.cpp',
                       'diagnostics.cpp', 'xmf_compat.cpp', 'disc_image.cpp', 'setup_win.cpp')], str(resource),
                   '-o', str(args.output), '-lbcrypt', '-lcomctl32', '-lshell32', '-lole32', '-luuid']
        subprocess.run(command, check=True)
    data = args.output.read_bytes()
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    if data[:2] != b'MZ' or data[pe:pe + 4] != b'PE\0\0' or struct.unpack_from('<H', data, pe + 4)[0] != 0x8664:
        raise ValueError('Expected a Windows x64 executable.')
    report = {'file': args.output.name, 'bytes': len(data), 'sha256': hashlib.sha256(data).hexdigest(),
              'windows_x64': True, 'python_runtime_required': False, 'prompt_artwork_embedded': True,
              'retail_game_files_embedded': False, 'homebrew_runtime_embedded': True,
              'homebrew_runtime_sha256': hashlib.sha256(runtime).hexdigest(),
              'settings_and_instructions_embedded': True,
              'required_game_asset_files': len(json.loads((ROOT / 'assets/game_manifest.json').read_text())['files']),
              'game_runtime_rebuilt': False, 'version': version,
              'homebrew_runtime_layout': 'ps2 (mapped to Switch controls on install when chosen)',
              'source_runtime_sha256': hashlib.sha256(source_runtime).hexdigest(),
              'compiler': subprocess.check_output([args.cxx, '--version'], text=True).splitlines()[0]}
    (ROOT / 'validation').mkdir(exist_ok=True)
    (ROOT / 'validation/windows_setup_build.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report))


if __name__ == '__main__':
    main()
