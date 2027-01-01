"""Run real host feature modules under ASan/UBSan, using private fixtures."""
import argparse, hashlib, json, os, subprocess
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]

def main():
    p = argparse.ArgumentParser(description=__doc__)
    for key in ['compiler', 'image', 'assets', 'out']:
        p.add_argument('--'+key, type=Path, required=True)
    a = p.parse_args(); a.out.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ)
    env['PATH'] = os.pathsep.join([str(a.compiler.parent), str(a.compiler.parent.parent/'x86_64-w64-mingw32/bin'), env.get('PATH','')])
    env['ASAN_OPTIONS'] = 'halt_on_error=1'
    env['UBSAN_OPTIONS'] = 'halt_on_error=1:print_stacktrace=1'
    cases = [
        ('core', 'features081_core_tests.cpp', ['profile_store.cpp'], [a.out/'profiles']),
        ('bridge', 'features081_guest_tests.cpp', ['profile_store.cpp'], [a.image, a.out/'bridge-profiles', a.out/'trampolines-private.bin']),
        ('menu', 'corrective081_menu_tests.cpp', ['host_menu.cpp', '../assets/xmf_texture.cpp'], [a.assets, a.image, a.out/'menu-private']),
        ('adaptive', 'adaptive081_policy_tests.cpp', [], []),
        ('expert', 'expert081_policy_tests.cpp', [], [])]
    reports = []
    for name, test, modules, args in cases:
        exe = a.out/(name+'.exe')
        inputs = [ROOT/'tests'/test] + [ROOT/'source/runtime/platform'/m for m in modules]
        command = [str(a.compiler), '-std=c++17', '-O2', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-I'+str(ROOT/'source'), *map(str, inputs), '-o', str(exe)]
        build = subprocess.run(command, env=env, capture_output=True, text=True)
        (a.out/(name+'-build.log')).write_text(build.stdout+build.stderr)
        assert build.returncode == 0, build.stderr[-3000:]
        r = subprocess.run([str(exe), *map(str, args)], env=env, capture_output=True, text=True)
        (a.out/(name+'.log')).write_text(r.stdout+r.stderr)
        assert r.returncode == 0, (name,r.returncode,r.stdout[-1000:],r.stderr[-4000:])
        assert not r.stderr.strip(), (name,r.stderr)
        row = json.loads(next(s for s in reversed(r.stdout.splitlines()) if s.startswith('{')))
        assert row['passed']; reports.append({'name':name, 'result':row})
        print('PASS sanitized '+name, flush=True)
    tracked = {f.relative_to(ROOT).as_posix():hashlib.sha256(f.read_bytes()).hexdigest() for f in (ROOT/'source/runtime/platform').glob('*') if f.name in ['profile_store.cpp','profile_store.h','host_menu.cpp','host_menu.h','feature_guest.inc','profile_overlay.inc','difficulty_rules.h','controller_mapping.h','adaptive_ai.h','expert_combat.h','controller_slots.h']}
    report = {'passed':True, 'sanitizers':['address','undefined'], 'halt_on_error':True, 'sanitizer_diagnostics':0, 'tests':reports, 'tracked_source_sha256':tracked, 'physical_switch_verified':False}
    (a.out/'sanitizers.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report))
if __name__ == '__main__': main()
