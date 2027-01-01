"""Intermediate-publication and helper invalidation within one real JIT block."""
import argparse
import hashlib
import json
from pathlib import Path
from locked60_empty_tag_tests import Harness,body


def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ['baseline','candidate','report']:p.add_argument('--'+n,type=Path,required=True)
    a=p.parse_args();old,new=Harness(a.baseline),Harness(a.candidate)
    helpers={'integer_alias':'8b02','clear':'dbe2','init':'dbe3','cw':'d96e20',
             'env':'d96640','sse':'f30f1006','native_sse':'0f28c1 0f58c2','status':'dfe0',
             'save_image':'dd7740','store_environment':'d97740'}
    cases=0;digest=hashlib.sha256();rows=[]
    for depth in range(1,9):
        for kind,middle in helpers.items():
            raw=body(depth,'same_block',True)
            at=raw.index(b'\x90')
            # A second successful balanced singleton publication precedes the
            # helper, exercising replacement of an intermediate tag mask too.
            raw=raw[:at]+bytes.fromhex('90 d94604 dd5f10 90 '+middle+' 90')+raw[at+1:]
            for h in [old,new]:h.code(raw)
            for top in range(8):
                for budget in [3,10000]:
                    for h in [old,new]:h.initialize(top=top)
                    total_a=total_b=0
                    for index in range(1000):
                        x,y=old.slice(budget),new.slice(budget)
                        assert x[:3]==y[:3],(depth,kind,top,budget,index)
                        total_a+=x[3];total_b+=y[3];digest.update(y[0]);digest.update(y[1])
                        if x[2]!=3:break
                    else:raise AssertionError(('unterminated',depth,kind,top,budget))
                    cases+=1
                    if depth==3 and top==1 and budget==10000:
                        rows.append({'helper':kind,'baseline_native_arm64_instructions':total_a,
                                     'candidate_native_arm64_instructions':total_b})
    # Later publications use the existing same-block bridge. This suite has
    # no linked cross-block recurrence: it must not use the new shortcut.
    assert new.hits==0 and old.helper_entries and new.helper_entries
    result={'passed':True,'cases':cases,'all_eight_starting_top_and_relative_output_heads':True,
            'real_helper_entry_clear_and_volatile_neon_gpr_nzcv_clobbers':True,
            'independent_physical_tag_fact_checks':new.hits,'workloads':rows,
            'sameblock_uses_existing_bridge_not_new_crossblock_shortcut':True,
            'state_sha256':digest.hexdigest(),
            'baseline_elf_sha256':hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
            'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
            'test_sha256':hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
            'switch_performance_measured':False,'scope':__doc__}
    a.report.write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8');print(json.dumps(result),flush=True)


if __name__=='__main__':main()
