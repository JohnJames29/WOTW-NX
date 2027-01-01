"""Materialized guest-bit branches: full flag truth table and exact budgets."""
import argparse,hashlib,json,struct
from pathlib import Path
from polish_cpu_tests import Runner
from locked60_adjacent_branch_tests import condition


def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('baseline','candidate','report'):p.add_argument('--'+name,type=Path,required=True)
    a=p.parse_args();old,new=Runner(a.baseline),Runner(a.candidate)
    n=0;states=hashlib.sha256();rows=[]
    for cc in range(16):
        code=bytes([0x70+cc,7])+bytes.fromhex('bb44332211 eb05 bbddccbbaa')
        for r in (old,new):r.code(code,jump_stop=True)
        for outcome in (False,True):
            warm_flags=next(f for f in range(4096) if condition(cc,f)==outcome)
            x=old.execute(eflags=warm_flags);y=new.execute(eflags=warm_flags)
            assert x[0]==y[0],(cc,outcome,'warm branch path')
        before=after=0
        for combination in range(64):
            flag_bits=[0,2,4,6,7,11]
            arithmetic=sum(1<<bit for i,bit in enumerate(flag_bits) if combination>>i&1)
            for upper in (2,0xfffff22a):
                flags=(upper&~0x8d5)|arithmetic
                kw={'eflags':flags,'gprs':{0:0xdeadbeef,1:0x87654321},'count':True}
                x=old.execute(**kw);y=new.execute(**kw)
                assert x[0]==y[0],(cc,hex(flags),'full state')
                actual_flags=struct.unpack_from('<I',y[0],36)[0]
                assert actual_flags==flags
                marker=struct.unpack_from('<I',y[0],12)[0]
                assert marker==(0xaabbccdd if condition(cc,flags) else 0x11223344)
                before+=x[1];after+=y[1];n+=1;states.update(y[0])
        for budget in (1,2,3,4,5,6):
            for flags in (2,0xad7,0xfffffad7):
                x=old.execute(eflags=flags,budget=budget);y=new.execute(eflags=flags,budget=budget)
                assert x[0]==y[0],(cc,budget,hex(flags));n+=1;states.update(y[0])
        assert after<=before,(cc,before,after)
        rows.append({'condition':cc,'baseline_arm64_instructions':before,'candidate_arm64_instructions':after})
    result={'passed':True,'cases':n,'full_arithmetic_flag_truth_table':True,
            'state_sha256':states.hexdigest(),'conditions':rows,
            'baseline_elf_sha256':hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
            'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
            'engine_startup':'Actual production data constructors; full parity table checked',
            'condition_counts_exclude_cold_compilation':True,
            'switch_performance_measured':False}
    a.report.write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result),flush=True)


if __name__=='__main__':main()
