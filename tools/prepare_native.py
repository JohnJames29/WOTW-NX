#!/usr/bin/env python3
"""Generate game-specific regions locally from the user's own Xbox executable."""
import argparse
import json
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from prepare_game import original_xbe


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--xbe', type=Path, required=True)
    parser.add_argument('--output', type=Path, default=ROOT / 'source/engine/native')
    parser.add_argument('--scratch-dir', type=Path, help='Optional writable temporary parent for restricted environments')
    args = parser.parse_args()
    data = original_xbe(args.xbe.read_bytes())
    addresses = json.loads((ROOT / 'tools/native_addresses.json').read_text())
    temporary_root=(args.scratch_dir or Path(tempfile.gettempdir())).resolve()
    temporary_root.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='wotw-native-',dir=temporary_root) as folder:
        folder = Path(folder).resolve()
        assert folder.parent==temporary_root
        image, declarations = folder / 'default.xbe', folder / 'addresses.h'
        image.write_bytes(data)
        declarations.write_text(''.join('void F_%08x();\n' % va for va in addresses))
        subprocess.run([sys.executable, str(ROOT / 'tools/generate_native.py'), str(image),
                        str(declarations), '--out', str(args.output)], check=True)
    print('Generated source locally. The original executable and temporary declarations are not copied into the repository.')


if __name__ == '__main__':
    main()
