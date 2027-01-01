"""Build/run one native differential test under AddressSanitizer and UBSan."""
import argparse, hashlib, json, os, subprocess
from pathlib import Path

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ['compiler','source','out','report']:p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--include',type=Path,action='append',default=[])
    p.add_argument('--track',type=Path,action='append',default=[])
    p.add_argument('--argument',action='append',default=[])
    a=p.parse_args();a.out.parent.mkdir(parents=True,exist_ok=True)
    env=dict(os.environ);env['PATH']=str(a.compiler.parent)+os.pathsep+env.get('PATH','')
    env['ASAN_OPTIONS']='halt_on_error=1';env['UBSAN_OPTIONS']='halt_on_error=1:print_stacktrace=1'
    subprocess.run([str(a.compiler),'-O2','-g','-std=c++17','-fsanitize=address,undefined',
        '-fno-sanitize-recover=all',*['-I'+str(x) for x in a.include],str(a.source),'-o',str(a.out)],env=env,check=True)
    r=subprocess.run([str(a.out.resolve()),*a.argument],env=env,capture_output=True,text=True)
    assert r.returncode==0,(r.returncode,r.stdout[-4000:],r.stderr[-4000:])
    assert not r.stderr.strip(),r.stderr
    result=json.loads(next(x for x in reversed(r.stdout.splitlines()) if x.startswith('{')))
    assert result['passed']
    result.update({'sanitizers':['address','undefined'],'halt_on_undefined_behavior':True,
        'sanitizer_diagnostics':0,'switch_performance_measured':False,
        'source_sha256':hashlib.sha256(a.source.read_bytes()).hexdigest(),
        'tracked_inputs':{x.name:hashlib.sha256(x.read_bytes()).hexdigest() for x in a.track}})
    # Sanitized host timings are retained as raw output, never used for speed claims.
    a.report.write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result))

if __name__=='__main__':main()
