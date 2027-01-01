"""Exercise the actual public EXE on Windows, with quiet CLI and private fixtures."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT), str(ROOT/'tools')]
from runtime_controls import mapped_runtime
from locked60_installer_tests import resources
from verify_release080 import metadata
from prepare_game import SWITCH_FONT_SHA, SWITCH_XBE_SHA, PS2_XBE_SHA


def sha(data):
    return hashlib.sha256(data).hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ['exe', 'source-dir', 'legacy-runtime', 'scratch-root', 'report']:
        p.add_argument('--'+name, type=Path, required=True)
    a = p.parse_args()
    temporary_root = a.scratch_root.resolve()
    temporary_root.mkdir(parents=True, exist_ok=True)
    exe = a.exe.resolve()
    payload = resources(exe.read_bytes())[201]
    manifest = json.loads((ROOT/'assets/game_manifest.json').read_text())['files']
    calls = 0
    with tempfile.TemporaryDirectory(prefix='actual-exe-', dir=temporary_root) as tmp:
        tmp = Path(tmp).resolve()
        assert tmp.parent == temporary_root
        def run(*args):
            nonlocal calls
            result = subprocess.run([str(exe), '--quiet', *map(str, args)], capture_output=True, timeout=180)
            calls += 1
            assert result.returncode == 0, (result.returncode, result.stdout, result.stderr)
        out, diag = tmp/'output', tmp/'diagnostics.json'
        common = ['--source-dir', a.source_dir.resolve(), '--output-dir', out]
        run(*common, '--style', 'switch', '--verify-only', '--diagnostics', diag)
        assert not out.exists()
        text = diag.read_text()
        diagnostic = json.loads(text)
        assert diagnostic['outcome'] == 'verified_only'
        assert str(a.source_dir.resolve()).lower() not in text.lower()
        assert str(temporary_root).lower() not in text.lower()
        # Diagnostic paths must be relative inventory names, never drive paths.
        assert ':\\' not in text and 'C:/' not in text
        sanitized_diagnostic = text
        run(*common, '--style', 'ps2')
        folder = out/'switch/Tom-and-Jerry-War-of-the-Whiskers'
        nro = folder/'WOTW-NX-v0.80.0.nro'
        assert nro.read_bytes() == mapped_runtime(payload, 'ps2')
        assert sha((folder/'default.xbe').read_bytes()) == PS2_XBE_SHA
        assert metadata(nro.read_bytes())['version'] == '0.80.0'
        # Exercise real legacy recognition and upgrade, preserving user state.
        nro.unlink()
        (folder/'wotw_switch_full_r16.nro').write_bytes(a.legacy_runtime.read_bytes())
        (folder/'_SAVES/release-test.sav').write_bytes(b'preserve save')
        (folder/'wotw.ini').write_bytes(b'preserve settings\n')
        run(*common, '--style', 'switch')
        assert nro.read_bytes() == mapped_runtime(payload, 'switch')
        assert not (folder/'wotw_switch_full_r16.nro').exists()
        assert (folder/'_SAVES/release-test.sav').read_bytes() == b'preserve save'
        assert (folder/'wotw.ini').read_bytes() == b'preserve settings\n'
        assert sha((folder/'default.xbe').read_bytes()) == SWITCH_XBE_SHA
        for entry in manifest:
            data = (folder/'game'/entry['path']).read_bytes()
            assert len(data) == entry['bytes']
            assert sha(data) == (SWITCH_FONT_SHA if entry['path'] == 'GFX/SFX/FONT.xmf' else entry['sha256'])
        run('--game-dir', folder, '--style', 'ps2')
        assert nro.read_bytes() == mapped_runtime(payload, 'ps2')
    (a.report.parent/'release080_sanitized_diagnostic.json').write_text(sanitized_diagnostic)
    report = {'passed': True, 'exe_sha256': sha(exe.read_bytes()), 'actual_windows_exe_cli_executed': True,
              'actual_exe_invocations': calls, 'verify_only_did_not_create_output': True,
              'diagnostics_exported_without_absolute_source_path': True,
              'diagnostic_outcome': diagnostic['outcome'], 'complete_install_and_legacy_r28_upgrade': True,
              'installed_nro_is_exact_new_payload_with_selected_controls': True, 'asset_files_checked': len(manifest),
              'settings_and_saves_preserved': True, 'prepared_folder_layout_change': True,
              'gui_interaction_tested': False, 'switch_hardware_tested': False}
    a.report.write_text(json.dumps(report, indent=2)+'\n')
    print(json.dumps(report))


if __name__ == '__main__':
    main()
