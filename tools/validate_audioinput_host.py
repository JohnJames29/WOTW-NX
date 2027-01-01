"""Native and sanitized production audio/shoulder integration tests."""
import argparse,hashlib,json,os,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('compiler','baseline-source','image','input-report','out'):p.add_argument('--'+n,type=Path,required=True)
    a=p.parse_args()
    for n in ('compiler','baseline_source','image','input_report','out'):setattr(a,n,getattr(a,n).resolve())
    a.out.mkdir(parents=True,exist_ok=True)
    env={**os.environ,'ASAN_OPTIONS':'halt_on_error=1','UBSAN_OPTIONS':'halt_on_error=1:print_stacktrace=1'}
    env['PATH']=os.pathsep.join([str(a.compiler.parent),str(a.compiler.parent.parent/'x86_64-w64-mingw32/bin'),env.get('PATH','')])
    includes=['-I'+str(ROOT/'source'),'-I'+str(ROOT/'tests/audio_stubs')]
    tracked={f.relative_to(ROOT).as_posix():hashlib.sha256(f.read_bytes()).hexdigest() for f in (ROOT/'source').rglob('*') if f.is_file()}
    def command(cmd,log):
        r=subprocess.run(list(map(str,cmd)),env=env,capture_output=True,text=True)
        (a.out/log).write_text(r.stdout+r.stderr,encoding='utf-8');assert not r.returncode,(log,r.stderr[-2000:],r.stdout[-1000:]);return r.stdout
    for label,test in [('audio','audioinput081_audio_tests.cpp'),('shoulders','audioinput081_shoulders_tests.cpp')]:
        sources=[ROOT/'tests'/test]+([ROOT/'source/runtime/snd/xadpcm.cpp'] if label=='audio' else [])
        for sanitized in (False,True):
            name=label+('-sanitizer' if sanitized else '-native');exe=a.out/(name+'.exe')
            flags=['-fsanitize=address,undefined','-fno-sanitize-recover=all'] if sanitized else []
            command([a.compiler,'-std=c++17','-O2','-g',*includes,*flags,*sources,'-o',exe],name+'-build.log')
            text=command([exe],name+'.log');row=json.loads(next(l for l in reversed(text.splitlines()) if l.startswith('{')));assert row['passed']
            row.update({'tracked_source_sha256':tracked,'test_sha256':hashlib.sha256(sources[0].read_bytes()).hexdigest(),'sanitizer_diagnostics':0,'sanitizers':['address','undefined'] if sanitized else []})
            (a.out/(name+'.json')).write_text(json.dumps(row,indent=2)+'\n');print('PASS',name,flush=True)
    probe=a.out/'baseline-probe.cpp'
    probe.write_text('#define WOTW_AUDIO_TEST_SOURCE "'+(a.baseline_source/'source/runtime/snd/switch_audio.cpp').as_posix()+'"\n#include "'+(ROOT/'tests/audioinput081_audio_tests.cpp').as_posix()+'"\n')
    old=a.out/'baseline-probe.exe';command([a.compiler,'-std=c++17','-O2',*includes,probe,ROOT/'source/runtime/snd/xadpcm.cpp','-o',old],'baseline-probe-build.log')
    command([sys.executable,ROOT/'tests/audioinput081_original_tests.py','--image',a.image,'--baseline-probe',old,'--candidate-probe',a.out/'audio-native.exe','--input-report',a.input_report,'--report',a.out/'original-integration.json'],'original-integration.log')
    row=json.loads((a.out/'original-integration.json').read_text());row['tracked_source_sha256']=tracked
    row['compiled_input_elf_sha256']=json.loads(a.input_report.read_text())['candidate_elf_sha256']
    (a.out/'original-integration.json').write_text(json.dumps(row,indent=2)+'\n')
    command([a.compiler,'--analyze','-std=c++17',*includes,'-Xanalyzer','-analyzer-output=text',ROOT/'tests/audioinput081_audio_tests.cpp',ROOT/'tests/audioinput081_shoulders_tests.cpp'],'static-analysis.log')
    assert not (a.out/'static-analysis.log').read_text().strip(),'See static-analysis.log'
    (a.out/'static-analysis.json').write_text(json.dumps({'passed':True,'findings':0,'tracked_source_sha256':tracked,'whole_program_analysis_claimed':False},indent=2)+'\n');print('PASS original integration and scoped static analysis')
if __name__=='__main__':main()
