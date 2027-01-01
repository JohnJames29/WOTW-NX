#!/usr/bin/env python3
"""Package the tested compatibility EXE and complete source without retail data."""
import argparse
import hashlib
import json
import shutil
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def sha(data):
    return hashlib.sha256(data).hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--exe', type=Path, default=ROOT / 'dist/Setup-WOTW.exe')
    p.add_argument('--out', type=Path, required=True)
    args = p.parse_args()
    test = json.loads((ROOT / 'validation/compatibility_tests.json').read_text())
    assert test['passed'] and test['actual_windows_exe_tested']
    assert sha(args.exe.read_bytes()) == test['exe_sha256']
    assert (ROOT / 'runtime/retained-runtime.nro').is_file()
    args.out.mkdir(parents=True, exist_ok=True)
    shutil.copy2(args.exe, args.out / 'Setup-WOTW.exe')
    for source, target in (
        ('INSTALL.md', 'INSTALL.md'),
        ('SUPPORTED_FILES.md', 'SUPPORTED_FILES.md'),
        ('docs/COMPATIBILITY_REPORT.md', 'COMPATIBILITY_REPORT.md'),
        ('validation/compatibility_tests.json', 'TEST_RESULTS.json'),
        ('validation/windows_setup_build.json', 'BUILD_RESULTS.json')):
        shutil.copy2(ROOT / source, args.out / target)
    files = {}
    excluded = {'dist', '.build-temp', '__pycache__', '.git'}
    forbidden = {'.xbe', '.iso', '.xmf', '.xmb', '.xmh', '.xbk', '.xbh', '.xad', '.xbd', '.exe', '.dll', '.o', '.pyc'}
    for f in sorted(ROOT.rglob('*')):
        if not f.is_file() or any(x in excluded for x in f.relative_to(ROOT).parts):
            continue
        assert f.suffix.lower() not in forbidden, 'Private/build payload in source: ' + f.name
        if f.suffix.lower() == '.nro':
            assert f.relative_to(ROOT).as_posix() == 'runtime/retained-runtime.nro'
        files['WOTW-NX/' + f.relative_to(ROOT).as_posix()] = f.read_bytes()
    sums = ''.join(sha(data) + '  ' + name + '\n' for name, data in files.items())
    files['SHA256SUMS.txt'] = sums.encode()
    archive = args.out / 'WOTW-NX-r21-source.zip'
    with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name, data in files.items():
            z.writestr(name, data)
    with zipfile.ZipFile(archive) as z:
        assert z.testzip() is None
        assert all(z.read(name) == data for name, data in files.items())
    (args.out / 'README.txt').write_text(
        'WOTW-NX r21 Xbox compatibility update\n\n'
        'Run Setup-WOTW.exe. Supply your own extracted Xbox game files.\n'
        'Python is not required. Read INSTALL.md and COMPATIBILITY_REPORT.md.\n'
        'Complete modified source, retained homebrew runtime, conversion code and tests\n'
        'are in WOTW-NX-r21-source.zip. No retail game data is bundled.\n'
        'The original Xbox executable code revision remains the verified one.\n'
        'Other unverified game revisions are reported separately and refused.\n',
        encoding='utf-8')
    sums = ''.join(sha(f.read_bytes()) + '  ' + f.name + '\n'
                   for f in sorted(args.out.iterdir()) if f.is_file() and f.name != 'SHA256SUMS.txt')
    (args.out / 'SHA256SUMS.txt').write_text(sums, encoding='ascii')
    release_zip = args.out.parent / (args.out.name + '.zip')
    with zipfile.ZipFile(release_zip, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for f in sorted(args.out.rglob('*')):
            if f.is_file():
                z.write(f, args.out.name + '/' + f.relative_to(args.out).as_posix())
    with zipfile.ZipFile(release_zip) as z:
        assert z.testzip() is None
    print(json.dumps({'exe_sha256': test['exe_sha256'], 'source_files': len(files),
                      'release_zip': release_zip.name, 'zip_bytes': release_zip.stat().st_size,
                      'zip_sha256': sha(release_zip.read_bytes()), 'retail_data_bundled': False}))


if __name__ == '__main__':
    main()
