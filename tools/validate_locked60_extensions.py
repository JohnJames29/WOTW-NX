"""Validate Locked60 changes using initialized production ARM64 and owned code.

These checks are not a complete match, Switch execution or performance timing.
"""
import argparse,concurrent.futures,hashlib,json,os,subprocess,sys,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ['baseline','candidate','xbe','out']:p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--jobs',type=int,default=2)
    p.add_argument('--resume',action='store_true',help='Reuse passed reports bound to identical ELFs and test files')
    a=p.parse_args();a.out.mkdir(parents=True,exist_ok=True)
    common=['--baseline',str(a.baseline.resolve()),'--candidate',str(a.candidate.resolve())]
    owned=['--xbe',str(a.xbe.resolve())]
    specs=[('fp_facts','locked60_fp_facts_tests.py',[]),
        ('fp_bounds','locked60_bounded_facts_tests.py',[]),
        ('store_forward','locked60_store_forward_tests.py',[]),
        ('partial_flags','locked60_partial_flags_tests.py',[]),
        ('memory_flags','locked60_memory_flags_tests.py',[]),
        ('mask_flags','locked60_mask_flags_tests.py',[]),
        ('adjacent_branches','locked60_adjacent_branch_tests.py',[]),
        ('arithmetic_publication','locked60_arithmetic_publication_tests.py',[]),
        ('bit_branches','locked60_bitbranch_tests.py',[]),
        ('link_generation','locked60_link_generation_tests.py',[]),
        ('hotspots','locked60_hotspot_replay_tests.py',owned),
        ('record_traversal','locked60_hotspot_replay_tests.py',owned+['--record-traversal']),
        ('warm_flag_loops','locked60_flags_warm_loop_tests.py',[]),
        ('empty_tag','locked60_empty_tag_tests.py',[]),
        ('empty_tag_sameblock','locked60_empty_tag_sameblock_tests.py',[]),
        ('proof_overflow','locked60_bound_proof_overflow_tests.py',['--reference',str(a.baseline.resolve())]),
        ('exact_bound','locked60_exact_bound_tests.py',[]),
        ('exact_bound_environment','locked60_exact_bound_environment_tests.py',[]),
        ('exact_bound_retail','locked60_exact_bound_retail_tests.py',owned),
        ('second_read_range','locked60_second_read_range_tests.py',[]),
        ('proven_load_offset','locked60_proven_load_offset_tests.py',[]),
        ('fi16_stack','locked60_fi16_stack_tests.py',[]),
        ('outlined_fallback','locked60_outline_tests.py',[])]
    # Bind shared helpers as well as entry points, including imported oracles.
    files={path.name for path in (ROOT/'tests').glob('*.py')}
    hashes={name:hashlib.sha256((ROOT/'tests'/name).read_bytes()).hexdigest() for name in files}
    retained=[];prior_attempts=[];suite=a.out/'locked60_extensions.json'
    if a.resume and suite.exists():
        previous=json.loads(suite.read_text())
        assert previous['harness_sha256']==hashes,'Test harness drift'
        assert previous['baseline_elf_sha256']==hashlib.sha256(a.baseline.read_bytes()).hexdigest()
        assert previous['candidate_elf_sha256']==hashlib.sha256(a.candidate.read_bytes()).hexdigest()
        prior_attempts=previous.get('prior_failed_attempts',[])
        for row in previous['tests']:
            if row['passed']:
                assert json.loads((a.out/row['report']).read_text())['passed']
                retained.append(row)
            else:
                prior_attempts.append(row)
                log=a.out/row['log']
                if log.exists():
                    (a.out/(row['name']+'.prior-attempt.log')).write_bytes(log.read_bytes())
        done={row['name'] for row in retained}
        specs=[spec for spec in specs if spec[0] not in done]
    def run(spec):
        name,script,args=spec;report=a.out/(name+'.json');log=a.out/(name+'.log');start=time.monotonic()
        cmd=[sys.executable,str(ROOT/'tests'/script),*common,*args,'--report',str(report.resolve())]
        with log.open('w',encoding='utf-8') as stream:r=subprocess.run(cmd,stdout=stream,stderr=subprocess.STDOUT,env=dict(os.environ,PYTHONUTF8='1'))
        passed=r.returncode==0 and report.exists() and json.loads(report.read_text())['passed']
        row={'name':name,'passed':passed,'exit_code':r.returncode,'elapsed_seconds':round(time.monotonic()-start,3),'report':report.name,'log':log.name}
        print(json.dumps(row),flush=True);return row
    with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as pool:rows=retained+list(pool.map(run,specs))
    result={'passed':all(r['passed'] for r in rows),'tests':rows,'harness_sha256':hashes,
        'baseline_elf_sha256':hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
        'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
        'engine_startup':'Production CPU/static-data constructors; parity table checked',
        'switch_gameplay_or_performance_measured':False,'prior_failed_attempts':prior_attempts}
    (a.out/'locked60_extensions.json').write_text(json.dumps(result,indent=2)+'\n')
    sys.exit(0 if result['passed'] else 1)

if __name__=='__main__':main()
