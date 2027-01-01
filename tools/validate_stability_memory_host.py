"""Native, ASan/UBSan and Clang-analysis memory/save endurance gates."""
import argparse,hashlib,json,os,subprocess
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('compiler','image','out'):p.add_argument('--'+n,type=Path,required=True)
    a=p.parse_args()
    for n in ('compiler','image','out'):setattr(a,n,getattr(a,n).resolve())
    a.out.mkdir(parents=True,exist_ok=True)
    env={**os.environ,'ASAN_OPTIONS':'halt_on_error=1','UBSAN_OPTIONS':'halt_on_error=1:print_stacktrace=1'}
    env['PATH']=os.pathsep.join([str(a.compiler.parent),str(a.compiler.parent.parent/'x86_64-w64-mingw32/bin'),env.get('PATH','')])
    cases=[('stability-memory','stability081_memory_tests.cpp','source/engine/guest_memory.cpp'),
           ('profile-endurance','stability081_profile_endurance_tests.cpp','source/runtime/platform/profile_store.cpp')]
    tracked={f.relative_to(ROOT).as_posix():hashlib.sha256(f.read_bytes()).hexdigest() for f in (ROOT/'source').rglob('*') if f.is_file()}
    for name,test,module in cases:
        inputs=[ROOT/'tests'/test,ROOT/module]
        for sanitized in (False,True):
            label=name+('-sanitizer' if sanitized else '-native');exe=a.out/(label+'.exe')
            flags=['-fsanitize=address,undefined','-fno-sanitize-recover=all'] if sanitized else []
            command=[str(a.compiler),'-std=c++17','-O2','-g','-I'+str(ROOT/'source'),*flags,*map(str,inputs),'-o',str(exe)]
            build=subprocess.run(command,env=env,capture_output=True,text=True)
            (a.out/(label+'-build.log')).write_text(build.stdout+build.stderr);assert build.returncode==0,build.stderr
            args=[a.image,a.out/(label+'-profiles')] if name=='profile-endurance' else []
            r=subprocess.run([str(exe),*map(str,args)],env=env,capture_output=True,text=True)
            (a.out/(label+'.log')).write_text(r.stdout+r.stderr)
            assert r.returncode==0 and not r.stderr.strip(),(label,r.returncode,r.stdout[-1000:],r.stderr[-3000:])
            row=json.loads(next(l for l in reversed(r.stdout.splitlines()) if l.startswith('{')));assert row['passed']
            row.update({'tracked_source_sha256':tracked,'test_sha256':hashlib.sha256(inputs[0].read_bytes()).hexdigest(),
                'execution':'native production modules/bridge with isolated fixtures','sanitizers':['address','undefined'] if sanitized else [],'sanitizer_diagnostics':0})
            (a.out/(label+'.json')).write_text(json.dumps(row,indent=2)+'\n');print('PASS',label,flush=True)
    command=[str(a.compiler),'--analyze','-std=c++17','-I'+str(ROOT/'source'),'-Xanalyzer','-analyzer-output=text',
             str(ROOT/'tests/stability081_memory_tests.cpp'),str(ROOT/'source/engine/guest_memory.cpp'),str(ROOT/'source/runtime/platform/profile_store.cpp')]
    r=subprocess.run(command,env=env,capture_output=True,text=True)
    (a.out/'static-analysis.log').write_text(r.stdout+r.stderr)
    assert r.returncode==0 and not r.stderr.strip(),'Static analysis produced findings; see static-analysis.log'
    (a.out/'static-analysis.json').write_text(json.dumps({'passed':True,'findings':0,'scope':['allocator/VM harness','guest_memory.cpp','profile_store.cpp'],
        'tracked_source_sha256':tracked,'whole_program_analysis_claimed':False},indent=2)+'\n');print('PASS static-analysis')
if __name__=='__main__':main()
