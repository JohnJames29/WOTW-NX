#!/usr/bin/env python3
"""Build the native conversion and installer fault-injection test drivers."""
import argparse
import os
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CORE = ROOT / 'tools/windows_setup'


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--cxx', default='g++')
    args = p.parse_args()
    out = ROOT / 'dist'
    out.mkdir(exist_ok=True)
    suffix = '.exe' if os.name == 'nt' else ''
    flags = [args.cxx, '-std=c++17', '-O2', '-Wall', '-Wextra']
    if os.name == 'nt':
        flags += ['-static']
    subprocess.run(flags+[str(ROOT/'tests/setup_host_driver.cpp'),str(CORE/'patch_core.cpp'),
                         '-o',str(out/('setup_host_driver'+suffix)),
                         '-lbcrypt' if os.name=='nt' else '-lcrypto'],check=True)
    subprocess.run(flags + [str(ROOT / 'tests/asset_compat_driver.cpp'), str(CORE / 'xmf_compat.cpp'),
                            '-o', str(out / ('asset_compat_driver' + suffix))], check=True)
    subprocess.run(flags + (['-municode'] if os.name == 'nt' else []) +
                   [str(ROOT / 'tests/installer_host_driver.cpp')] +
                   [str(CORE / n) for n in ('patch_core.cpp', 'installer_core.cpp', 'asset_validation.cpp',
                                            'diagnostics.cpp', 'xmf_compat.cpp', 'disc_image.cpp')] +
                   ['-o', str(out / ('installer_host_driver' + suffix)),
                    '-lbcrypt' if os.name == 'nt' else '-lcrypto'], check=True)


if __name__ == '__main__':
    main()
