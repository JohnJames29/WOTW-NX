"""Check the complete runtime delta against the preserved r24 source."""
import argparse, difflib, hashlib, json, re
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
CHANGED={'main.cpp','engine/x86_interp.cpp','engine/jit/jit_emit.cpp',
         'engine/jit/jit_x87_inline.inc','runtime/platform/asset_read_cache.h',
         'runtime/platform/vertex_reuse.h','runtime/snd/switch_audio.cpp'}
ADDED={'engine/jit/jit_sse.h','runtime/platform/render_geometry.h'}

def sha(b): return hashlib.sha256(b).hexdigest()

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--baseline',type=Path,required=True);a=p.parse_args()
    old=a.baseline/'source';new=ROOT/'source';changed=[];added=[];same=[];diff=[];inputs={}
    for f in sorted(new.rglob('*')):
        if not f.is_file():continue
        rel=f.relative_to(new).as_posix();b=f.read_bytes();inputs[rel]=sha(b);before=old/rel
        if not before.exists():added.append(rel)
        elif before.read_bytes()!=b:changed.append(rel)
        else:same.append(rel);continue
        diff.extend(difflib.unified_diff(before.read_text(encoding='utf-8-sig').splitlines(True) if before.exists() else [],
                    b.decode('utf-8-sig').splitlines(True),'r24/'+rel,'r25/'+rel))
    assert set(changed)==CHANGED and set(added)==ADDED,(changed,added)
    assert {f.relative_to(old).as_posix() for f in old.rglob('*') if f.is_file()} <= set(inputs),'Runtime file removed'
    main_old=(old/'main.cpp').read_text(encoding='utf-8-sig');main_new=(new/'main.cpp').read_text(encoding='utf-8-sig')
    activation=main_old.split('case H_Swap:{',1)[1].split('gClockBoost.Poll();',1)[0]
    assert main_new.split('case H_Swap:{',1)[1].startswith(activation),'RAM activation changed'
    # Allow the renderer-independent enum spelling to remain byte identical.
    enum=lambda s:s[s.index('enum PlatformHook:'):s.index('};',s.index('enum PlatformHook:'))+2]
    assert enum(main_old)==enum(main_new)
    # Compare all GLSL source string literals, including render-to-texture/upscale.
    shaders=lambda s:re.findall(r'"(?:[^"\\]|\\.)*gl_Position(?:[^"\\]|\\.)*"|"(?:[^"\\]|\\.)*gl_FragColor(?:[^"\\]|\\.)*"',s)
    assert shaders(main_old) and shaders(main_old)==shaders(main_new),'GLSL changed'
    start='static uint32_t fillXInput('
    if start not in main_old:start='static bool fillXInput('
    assert start in main_old
    def body(s,marker):
        at=s.index(marker);begin=s.index('{',at);end=begin+1;depth=1
        while depth:
            depth+=(s[end]=='{')-(s[end]=='}');end+=1
        return s[at:end]
    assert body(main_old,start)==body(main_new,start),'Input mapping changed'
    ao=(old/'runtime/snd/switch_audio.cpp').read_text();an=(new/'runtime/snd/switch_audio.cpp').read_text()
    assert ao.replace(body(ao,'void mix(Output& b)'),'<mixer>')==an.replace(body(an,'void mix(Output& b)'),'<mixer>'),'Audio outside mixer changed'
    # Explicitly protect functionality that failed in r22 or is outside this pass.
    for rel in ['engine/frame_ledger.h','engine/x87_fast.cpp','runtime/platform/config.cpp','runtime/platform/config.h']:
        assert rel in same,rel
    assert main_new.count('glVertexAttribPointer(gRCol,4,GL_UNSIGNED_BYTE,GL_TRUE')==3
    out={'passed':True,'baseline':'preserved r24','changed_runtime_files':changed,'added_runtime_files':added,
         'unchanged_runtime_file_count':len(same),'all_other_runtime_files_unchanged':True,
         'first_swap_ram_activation_unchanged':True,'input_mapping_function_unchanged':True,
         'all_glsl_sources_unchanged':True,'audio_outside_mixer_unchanged':True,
         'x87_cpp_semantics_and_phase_ledger_unchanged':True,'source_sha256':inputs,
         'physical_switch_validated':False}
    (ROOT/'validation/maximum_source_audit.json').write_text(json.dumps(out,indent=2)+'\n')
    (ROOT/'validation/maximum_runtime_changes.diff').write_text(''.join(diff),encoding='utf-8')
    print(json.dumps({k:v for k,v in out.items() if k!='source_sha256'}))

if __name__=='__main__':main()
