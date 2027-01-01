"""Require restored runtime bytes to match the actual hardware-confirmed NRO.

Only the two GNU build-ID descriptors may differ inside the NRO program.
Launcher version/icon assets are outside the program. This is not an FPS test.
"""
import argparse
import hashlib
import json
import struct
import zipfile
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
WORKING_SHA='ecdc6bb9c364b4e3427a1cca8c563ed9b424fa1f61abb4daed9ae359acaf9997'
NOTE=bytes.fromhex('040000001400000003000000474e5500')


def sha(b):return hashlib.sha256(b).hexdigest()


def normalize(b):
    size=struct.unpack_from('<I',b,24)[0];assert size==7131136
    b=bytearray(b[:size]);note=b.find(NOTE);assert note>=0 and b.find(NOTE,note+1)==-1
    assert b[0x40:0x54]==b[note+16:note+36]
    b[0x40:0x60]=b'\0'*32;b[note+16:note+36]=b'\0'*20
    return bytes(b),note


def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('working-nro','candidate-nro','source-checkpoint','report'):p.add_argument('--'+n,type=Path,required=True)
    a=p.parse_args();working=a.working_nro.read_bytes();candidate=a.candidate_nro.read_bytes()
    assert sha(working)==WORKING_SHA,'Incorrect baseline: use the actual retained r20 NRO'
    old,note=normalize(working);new,newnote=normalize(candidate);assert note==newnote and old==new,'Runtime differs from confirmed baseline'
    with zipfile.ZipFile(a.source_checkpoint) as z:
        source={n.split('/',1)[1]:z.read(n) for n in z.namelist() if n.startswith('WOTW-NX/') and not n.endswith('/')}
    before=source['source/main.cpp'].decode('utf-8-sig').replace('\r\n','\n')
    restored=before.replace('case H_Swap:{gClockBoost.Poll();','case H_Swap:{if(gSwapCount==0&&gGameplayLog.Capacity()){std::printf("[log] gameplay diagnostics now retained in RAM; clean exit saves them\\n");gGameplayLog.Defer();}gClockBoost.Poll();')
    assert (ROOT/'source/main.cpp').read_text(encoding='utf-8-sig')==restored,'Unexpected extra runtime edit'
    count=0
    for name,data in source.items():
        if name.startswith('source/') and name!='source/main.cpp':
            assert (ROOT/name).read_bytes()==data,name;count+=1
    assert not (ROOT/'source/runtime/platform/world_mesh_cache.h').exists()
    assert not (ROOT/'source/engine/jit/jit_sse.h').exists()
    report={'passed':True,'actual_working_nro_sha256':sha(working),'candidate_nro_sha256':sha(candidate),
        'program_bytes':len(new),'runtime_identical_except_gnu_build_id':True,
        'allowed_metadata_ranges':[{'offset':'0x40','bytes':32},{'offset':hex(note+16),'bytes':20}],
        'normalized_program_sha256':sha(new),'baseline_runtime_files_unchanged':count,
        'main_only_change':'Restore first-swap RAM-log activation present in the confirmed NRO but absent from the stale source',
        'r22_world_cache_packed_sse_counter_and_sequential_read_changes_reverted':True,
        'physical_switch_performance_verified':False}
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report,indent=2))


if __name__=='__main__':main()
