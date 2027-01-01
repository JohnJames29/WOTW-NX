"""Actual ARM64 differential for x87 bridge permutations and proof reuse."""
import argparse,hashlib,json,struct
from pathlib import Path
from jit_workload_tests import setup
from maximum_fp_edge_tests import execute

def code_for(head,mask,helper=False):
    # Establish the first `head` stack values through the original cold seam.
    # Reading them before filling the stack makes all eight final registers
    # known to the preceding island. Its relative rotation is exactly `head`.
    initial=head if head else 8
    raw=b''.join(bytes([0xd9,0x46,i*4]) for i in range(initial))+b'\x90'
    raw+=b''.join(bytes([0xd8,0xd0+i]) for i in range(initial))
    if head:raw+=b''.join(bytes([0xd9,0x46,i*4]) for i in range(initial,8))
    raw+=b'\x90'
    if helper:raw+=bytes.fromhex('dbe2 90') # FNCLEX helper invalidates resident context.
    # Squaring between additions makes source order observable, rather than
    # accidentally accepting a permutation whose plain sum would be identical.
    for i in range(1,8):
        if mask&(1<<i):raw+=bytes([0xd8,0xc8,0xd8,0xc0+i])
    if mask==1:raw+=bytes.fromhex('d9e1') # FABS reads ST0 on the identity-only case.
    raw+=bytes.fromhex('dd1f 90')+bytes.fromhex('ddd8')*7+b'\xc3'
    return raw

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--baseline',required=True);p.add_argument('--candidate',required=True);p.add_argument('--report',required=True)
    a=p.parse_args();old=setup(a.baseline);new=setup(a.candidate)
    for e in [old,new]:e.uc.hook_del(e.counter_hook)
    source=struct.pack('<8f',.125,-.25,.375,-.5,.625,-.75,.875,-1.0)
    n=0;digest=hashlib.sha256()
    for helper in [False,True]:
        for head in range(8):
            for mask in range(1,256,2):
                code=code_for(head,mask,helper)
                x=execute(old,code,source);y=execute(new,code,source)
                assert x==y,(head,mask,helper,[(i,a,b) for i,(a,b) in enumerate(zip(x,y)) if a!=b][:20])
                digest.update(y);n+=1
            print('head',head,'helper',helper,'passed',flush=True)
    report={'passed':True,'cases':n,'all_eight_rotations':True,'all_128_source_masks_containing_st0':True,
        'helper_invalidations_tested':True,'state_memory_retire_and_fault_results_identical':True,
        'result_sha256':digest.hexdigest(),'switch_performance_measured':False,
        'baseline_elf_sha256':hashlib.sha256(Path(a.baseline).read_bytes()).hexdigest(),
        'candidate_elf_sha256':hashlib.sha256(Path(a.candidate).read_bytes()).hexdigest()}
    Path(a.report).write_text(json.dumps(report,indent=2)+'\n');print(report,flush=True)
if __name__=='__main__':main()
