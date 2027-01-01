"""Constrain final-polish changes and bind replayed geometry to current functions."""
import argparse,difflib,hashlib,json,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tests'))
from maximum_geometry_replay import function
CHANGED={'main.cpp','engine/x86_interp.cpp','engine/jit/jit_blocks.cpp','engine/jit/jit_emit.cpp',
         'engine/jit/jit_sse.h','engine/jit/jit_x87_inline.inc'}
ADDED={'runtime/platform/static_geometry.h','runtime/platform/index_packets.h','runtime/platform/pushbuffer_texture_memo.h'}
def sha(b):return hashlib.sha256(b).hexdigest()
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--baseline',type=Path,required=True);p.add_argument('--geometry-source',type=Path,required=True);a=p.parse_args()
    old=a.baseline/'source';new=ROOT/'source';changed=[];added=[];same=[];inputs={};diff=[]
    for f in sorted(new.rglob('*')):
        if not f.is_file():continue
        rel=f.relative_to(new).as_posix();b=f.read_bytes();inputs[rel]=sha(b);before=old/rel
        if not before.exists():added.append(rel)
        elif b!=before.read_bytes():changed.append(rel)
        else:same.append(rel);continue
        diff.extend(difflib.unified_diff(before.read_text(encoding='utf-8-sig').splitlines(True) if before.exists() else [],b.decode('utf-8-sig').splitlines(True),'r25/'+rel,'r26/'+rel))
    assert set(changed)==CHANGED and set(added)==ADDED,(changed,added)
    assert {f.relative_to(old).as_posix() for f in old.rglob('*') if f.is_file()}<=set(inputs)
    mo=(old/'main.cpp').read_text(encoding='utf-8-sig');mn=(new/'main.cpp').read_text(encoding='utf-8-sig')
    def normalized_main(s):
        for marker in ['draw3D(','runPushBuffer(']:s=s.replace(function(s,marker),'<reviewed-render-function>\n')
        for header in ADDED:s=s.replace('#include "'+header+'"\n','')
        return s.replace('r26 final performance polish 0.76.0-rc1','r25 CPU and geometry performance 0.75.0-rc1')
    assert normalized_main(mo)==normalized_main(mn),'Unreviewed main/UI/input/GL/audio/IO change'
    replay=a.geometry_source.read_text();candidate=replay.split('namespace now {',1)[1]
    renderer={}
    for marker in ['fillRawTransform(','sameDrawState(','beginDrawVertices(','drawBatch(','triangulate(','makeRV(','drawUI(','draw3D(','runPushBuffer(']:
        body=function(mn,marker);assert body in candidate,marker
        renderer[marker]=sha(body.encode())
    for rel in ['engine/frame_ledger.h','engine/x87_fast.cpp','engine/x87_exact.cpp',
                'runtime/snd/switch_audio.cpp','runtime/platform/asset_read_cache.h',
                'runtime/platform/config.cpp','runtime/platform/config.h','runtime/platform/render_geometry.h',
                'runtime/platform/vertex_reuse.h','runtime/assets/texture_hash.h']:
        assert rel in same,rel
    report={'passed':True,'baseline':'hardware-tested r25','changed_runtime_files':changed,'added_runtime_files':added,
        'unchanged_runtime_files':len(same),'source_sha256':inputs,'renderer_functions_sha256':renderer,
        'replayed_geometry_source_sha256':sha(a.geometry_source.read_bytes()),
        'all_replayed_renderer_functions_match_final_source':True,'main_outside_two_renderer_functions_includes_and_banner_unchanged':True,
        'input_shaders_audio_io_settings_logging_and_guest_fp_cpp_unchanged':True,
        'new_candidate_physical_switch_verified':False}
    (ROOT/'validation/polish_source_audit.json').write_text(json.dumps(report,indent=2)+'\n')
    (ROOT/'validation/polish_runtime_changes.diff').write_text(''.join(diff),encoding='utf-8')
    print(json.dumps({k:v for k,v in report.items() if k not in ['source_sha256','renderer_functions_sha256']}))
if __name__=='__main__':main()
