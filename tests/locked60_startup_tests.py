"""Verify production constructor provenance and reject a zero-parity-table mutant."""
import argparse,hashlib,json,struct
from pathlib import Path
from polish_cpu_tests import Runner

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for k in ['baseline','candidate','report']:p.add_argument('--'+k,type=Path,required=True)
    a=p.parse_args();rows=[]
    for path in [a.baseline,a.candidate]:
        r=Runner(path);e=r.e;u=r.u;section=e.sections['.init_array']
        pointers=set(struct.unpack('<'+'Q'*(section[5]//8),u.mem_read(e.BASE+section[3],section[5])))
        for name in e.startup_constructors:assert e.BASE+e.symbols[name][0] in pointers,name
        assert e.parity_initialized
        # TEST AL,3 with AL=0 must set PF. The two-bit mask intentionally keeps
        # the production table lookup in both engines; zero/single-bit masks
        # now have an equivalent table-independent specialization. JP chooses
        # the second marker. This checks
        # real guest control flow rather than comparing two copies of a table.
        r.code(bytes.fromhex('a803 7a07 bb44332211 eb05 bbddccbbaa'),jump_stop=True)
        good=r.execute(gprs={0:0});assert struct.unpack_from('<I',good[0],12)[0]==0xaabbccdd
        parity=e.symbol('L8g_parityE');u.mem_write(parity,bytes(256))
        bad=r.execute(gprs={0:0});assert struct.unpack_from('<I',bad[0],12)[0]==0x11223344
        e.call(e.BASE+e.symbols['_GLOBAL__sub_I__ZN2tj6engine12g_instrTotalE'][0])
        assert bytes(u.mem_read(parity,256))==bytes(1-(v.bit_count()&1) for v in range(256))
        restored=r.execute(gprs={0:0});assert restored[0]==good[0]
        rows.append({'elf_sha256':hashlib.sha256(path.read_bytes()).hexdigest(),
            'constructors_verified_in_production_init_array':e.startup_constructors,
            'all256_parity_entries_checked':True,'zero_table_mutant_changes_guest_branch_and_is_rejected':True,
            'actual_production_constructor_restores_original_result':True})
    result={'passed':True,'engines':rows,'runtime_source_modified_for_test':False,'switch_performance_measured':False}
    a.report.write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result),flush=True)

if __name__=='__main__':main()
