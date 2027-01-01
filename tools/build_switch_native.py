#!/usr/bin/env python3
"""Build on Windows without relying on an MSYS shell; uses the normal devkitA64 flags."""
import argparse
import concurrent.futures
import hashlib
import json
import os
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--devkitpro', type=Path, default=Path('C:/devkitPro'))
    p.add_argument('--portlibs', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--version', default='1.0.0')
    p.add_argument('--jobs', type=int, default=6)
    args = p.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True,exist_ok=True)
    dkp = args.devkitpro.resolve()
    env = dict(os.environ,DEVKITPRO=dkp.as_posix())
    exe = '.exe' if os.name == 'nt' else ''
    cc = dkp/('devkitA64/bin/aarch64-none-elf-gcc'+exe)
    cxx = dkp/('devkitA64/bin/aarch64-none-elf-g++'+exe)
    common = ['-g','-Wall','-O3','-fstack-usage','-fomit-frame-pointer','-ffunction-sections','-fdata-sections',
              '-march=armv8-a+crc+crypto','-mtune=cortex-a57','-mtp=soft','-fPIE',
              '-D_GNU_SOURCE=1','-D__SWITCH__','-DTJ_SWITCH_TRANSLATED',
              '-DSOFTFLOAT_FAST_INT64','-DLITTLEENDIAN=1',
              '-DTJ_SWITCH_CONTROLS=1']
    for inc in [ROOT/'source',ROOT/'source/softfloat',dkp/'libnx/include',args.portlibs/'include',out]:
        common+=['-I'+str(inc.resolve())]
    folders=['source','source/engine','source/softfloat','source/runtime/assets',
             'source/runtime/platform','source/runtime/snd','source/runtime/gfx']
    # Match the Makefile: all C++ translation units in folder order, then C.
    sources=[f for suffix in ('.cpp','.c','.s') for folder in folders
             for f in sorted((ROOT/folder).glob('*'+suffix))]
    def compile(f):
        obj=out/(f.stem+'.o')
        flags = (['-std=gnu++17','-fno-rtti','-fno-exceptions'] if f.suffix=='.cpp' else
                 ['-Wa,-I'+str(ROOT)] if f.suffix=='.s' else
                 ['-DINLINE_LEVEL=5','-DSOFTFLOAT_FAST_DIV32TO16','-DSOFTFLOAT_FAST_DIV64TO32'])
        command=[str(cxx if f.suffix=='.cpp' else cc),*common,*flags,'-c',str(f),'-o',str(obj)]
        r=subprocess.run(command,capture_output=True,text=True,env=env)
        if r.returncode:
            raise RuntimeError(f.name+'\n'+r.stdout+r.stderr)
        if r.stderr:
            (out/(f.stem+'.warnings.txt')).write_text(r.stderr)
        return obj
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        objects=list(pool.map(compile,sources))
    print('Compiled',len(objects),'translation units',flush=True)
    target=out/'wotw_nx'
    artifact=lambda suffix: Path(str(target)+suffix)
    link=[str(cxx),'-specs='+str(dkp/'libnx/switch.specs'),*common,
          '-Wl,--gc-sections,-Map,'+str(artifact('.map')),
          *map(str,objects),'-L'+str(args.portlibs.resolve()/'lib'),'-L'+str(dkp/'libnx/lib'),
          '-ldeko3d','-lEGL','-lGLESv2','-lglapi','-ldrm_nouveau','-lnx','-lm','-o',str(artifact('.elf'))]
    subprocess.run(link,env=env,check=True)
    subprocess.run([str(dkp/('tools/bin/nacptool'+exe)),'--create','Tom and Jerry War of the Whiskers',
                    'JohnJames29',args.version,str(artifact('.nacp'))],check=True)
    subprocess.run([str(dkp/('tools/bin/elf2nro'+exe)),str(artifact('.elf')),str(artifact('.nro')),
                    '--nacp='+str(artifact('.nacp')),'--icon='+str(ROOT/'assets/public_icon.jpg')],check=True)
    data=artifact('.nro').read_bytes()
    report={'nro_bytes':len(data),'nro_sha256':hashlib.sha256(data).hexdigest(),
            'style':'unified','version':args.version,'translation_units':len(objects),
            'compiler':subprocess.check_output([str(cxx),'--version'],text=True).splitlines()[0]}
    (out/'build.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report),flush=True)


if __name__=='__main__':
    main()
