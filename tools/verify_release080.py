"""Verify the metadata-only release against the preserved r28 implementation."""
import argparse
import ctypes
import difflib
import hashlib
import json
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT), str(ROOT/'tools')]
from package_r25_release import verify_elf
from locked60_installer_tests import resources
from runtime_controls import mapped_runtime
from update_launcher import customize, TITLE, AUTHOR


def sha(data):
    return hashlib.sha256(data).hexdigest()


def metadata(data):
    end = struct.unpack_from('<I', data, 24)[0]
    magic, version, iconoff, iconsize, nacpoff, nacpsize, ro, rs = struct.unpack_from('<4sI6Q', data, end)
    assert magic == b'ASET' and version == 0 and nacpsize == 0x4000 and ro == rs == 0
    assert end + max(iconoff+iconsize, nacpoff+nacpsize) == len(data)
    nacp = data[end+nacpoff:end+nacpoff+nacpsize]
    read = lambda at, size: nacp[at:at+size].split(b'\0', 1)[0].decode()
    return {'version': read(0x3060, 16),
            'titles': [read(i*0x300, 0x200) for i in range(16)],
            'authors': [read(i*0x300+0x200, 0x100) for i in range(16)],
            'icon_sha256': sha(data[end+iconoff:end+iconoff+iconsize])}


def windows_version(path):
    api = ctypes.WinDLL('version', use_last_error=True)
    api.GetFileVersionInfoSizeW.argtypes = [ctypes.c_wchar_p, ctypes.POINTER(ctypes.c_uint)]
    api.GetFileVersionInfoW.argtypes = [ctypes.c_wchar_p, ctypes.c_uint, ctypes.c_uint, ctypes.c_void_p]
    api.VerQueryValueW.argtypes = [ctypes.c_void_p, ctypes.c_wchar_p, ctypes.POINTER(ctypes.c_void_p), ctypes.POINTER(ctypes.c_uint)]
    ignored = ctypes.c_uint()
    size = api.GetFileVersionInfoSizeW(str(path.resolve()), ctypes.byref(ignored))
    assert size
    buffer = ctypes.create_string_buffer(size)
    assert api.GetFileVersionInfoW(str(path.resolve()), 0, size, buffer)
    value, length = ctypes.c_void_p(), ctypes.c_uint()
    assert api.VerQueryValueW(buffer, '\\', ctypes.byref(value), ctypes.byref(length))
    fixed = struct.unpack('<13I', ctypes.string_at(value, length.value))
    assert fixed[0] == 0xfeef04bd
    numbers = [[fixed[i] >> 16, fixed[i] & 65535, fixed[i+1] >> 16, fixed[i+1] & 65535] for i in (2, 4)]
    assert numbers == [[0, 80, 0, 0]] * 2
    strings = {}
    for name in ['FileVersion', 'ProductVersion', 'OriginalFilename']:
        assert api.VerQueryValueW(buffer, '\\StringFileInfo\\040904b0\\'+name, ctypes.byref(value), ctypes.byref(length))
        strings[name] = ctypes.wstring_at(value, length.value).rstrip('\0')
    assert strings == {'FileVersion': '0.80.0', 'ProductVersion': '0.80.0', 'OriginalFilename': 'Setup-WOTW.exe'}
    return {'fixed_file_version': numbers[0], 'fixed_product_version': numbers[1], **strings}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ['baseline-source', 'preserved', 'runtime', 'elf', 'setup', 'report']:
        p.add_argument('--'+name, type=Path, required=True)
    a = p.parse_args()
    old, new = a.baseline_source/'source', ROOT/'source'
    before = {f.relative_to(old).as_posix(): sha(f.read_bytes()) for f in old.rglob('*') if f.is_file()}
    after = {f.relative_to(new).as_posix(): sha(f.read_bytes()) for f in new.rglob('*') if f.is_file()}
    assert before.keys() == after.keys()
    changed = [rel for rel in before if before[rel] != after[rel]]
    assert changed == ['main.cpp'], changed
    source_old = (old/'main.cpp').read_text()
    source_new = (new/'main.cpp').read_text()
    oldlabel = 'r28 performance campaign 0.78.0-rc1'
    newlabel = 'WOTW-NX 0.80.0'
    assert source_old.count(oldlabel) == source_new.count(newlabel) == 1
    assert source_old.replace(oldlabel, newlabel) == source_new
    diff = ''.join(difflib.unified_diff(source_old.splitlines(True), source_new.splitlines(True), 'r28/source/main.cpp', 'v0.80.0/source/main.cpp'))
    (a.report.parent/'release080_runtime_changes.diff').write_text(diff)
    assert (a.baseline_source/'wotw.ini').read_bytes() == (ROOT/'wotw.ini').read_bytes()
    makeold = (a.baseline_source/'Makefile').read_text()
    makenew = (ROOT/'Makefile').read_text()
    assert makeold.replace('TARGET      := wotw_switch_full_r16', 'TARGET      := WOTW-NX-v0.80.0').replace('APP_VERSION := 0.78.0-rc1', 'APP_VERSION := 0.80.0') == makenew
    retained = json.loads((a.baseline_source/'assets/runtime_profiles.json').read_text())
    profiles = json.loads((ROOT/'assets/runtime_profiles.json').read_text())
    assert all(row in profiles for row in retained), 'Legacy compatibility profile changed'
    for name, row in json.loads((a.preserved/'SHA256.json').read_text()).items():
        data = (a.preserved/name).read_bytes()
        assert sha(data) == row['sha256'] and len(data) == row['bytes']
    nro, elf, exe = (f.read_bytes() for f in [a.runtime, a.elf, a.setup])
    assert a.runtime.name == 'WOTW-NX-v0.80.0.nro' and a.setup.name == 'Setup-WOTW.exe'
    assert verify_elf(nro, elf) == ['.text', '.rodata', '.data']
    oldmeta = metadata((a.preserved/'r28-tested.nro').read_bytes())
    current = metadata(nro)
    assert current['version'] == '0.80.0'
    for key in ['titles', 'authors', 'icon_sha256']:
        assert current[key] == oldmeta[key], key
    assert b'WOTW-NX 0.80.0' in nro and b'process started [r28 performance campaign' not in nro
    payload = resources(exe)
    expected_payload, _ = customize(mapped_runtime(nro, 'ps2'), (ROOT/'assets/public_icon.jpg').read_bytes(), True)
    assert payload[201] == expected_payload
    installed = metadata(payload[201])
    assert installed['version'] == current['version'] and installed['icon_sha256'] == current['icon_sha256']
    assert installed['titles'] == [TITLE]*16 and installed['authors'] == [AUTHOR]*16
    assert payload[202] == (ROOT/'wotw.ini').read_bytes()
    assert payload[203] == (ROOT/'INSTALL.md').read_bytes()
    assert nro == (ROOT/'runtime/retained-runtime.nro').read_bytes()
    version = windows_version(a.setup)
    build = json.loads((a.runtime.parent/'build.json').read_text())
    assert build['translation_units'] == 73 and build['version'] == '0.80.0' and build['nro_sha256'] == sha(nro)
    result = {'passed': True, 'version': '0.80.0', 'nro_filename': a.runtime.name, 'setup_filename': a.setup.name,
              'nacp_version': current['version'], 'title_author_icon_preserved': True,
              'windows_version_metadata': version, 'runtime_only_startup_label_changed': True,
              'changed_runtime_files': changed, 'unchanged_runtime_files': len(before)-1,
              'gameplay_configuration_unchanged': True, 'all_legacy_runtime_profiles_preserved': True,
              'installer_payload_is_exact_new_runtime_ps2_mapping_with_existing_launcher_normalization': True,
              'protected_r28_checkpoint_verified': True,
              'candidate_nro_sha256': sha(nro), 'candidate_elf_sha256': sha(elf), 'setup_sha256': sha(exe),
              'runtime_sha256': after, 'all_73_translation_units_rebuilt': True,
              'r28_hardware_playtesting': 'User reported smooth four-player Ice/Snow and Desert/Wild West gameplay',
              'v080_rebuild_hardware_tested': False, 'locked60_guarantee': False}
    a.report.write_text(json.dumps(result, indent=2)+'\n')
    print(json.dumps({k: v for k, v in result.items() if k != 'runtime_sha256'}))


if __name__ == '__main__':
    main()
