"""Verify the r27 checkpoint and constrain the development runtime changes."""
import argparse,difflib,hashlib,json,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tests'))
from maximum_geometry_replay import function

def sha(data):return hashlib.sha256(data).hexdigest()

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--baseline',type=Path,required=True);p.add_argument('--preserved',type=Path,required=True)
    p.add_argument('--geometry-source',type=Path,required=True);p.add_argument('--out',type=Path,required=True)
    p.add_argument('--expected-banner',help='Only this exact replacement startup label is permitted')
    a=p.parse_args();old=a.baseline/'source';new=ROOT/'source';a.out.mkdir(parents=True,exist_ok=True)
    before={f.relative_to(old).as_posix():sha(f.read_bytes()) for f in old.rglob('*') if f.is_file()}
    after={f.relative_to(new).as_posix():sha(f.read_bytes()) for f in new.rglob('*') if f.is_file()}
    changed=sorted(k for k in before.keys()|after.keys() if before.get(k)!=after.get(k))
    assert set(changed)=={'main.cpp','engine/frame_histogram.h','engine/jit/jit_emit.cpp',
        'engine/jit/jit_blocks.cpp','engine/jit/jit_arm64.h','engine/jit/jit_x87_inline.inc','runtime/platform/vertex_reuse.h'},changed
    baseline=(old/'main.cpp').read_text(encoding='utf-8-sig');candidate=(new/'main.cpp').read_text(encoding='utf-8-sig')
    # Main changes are existing-tick diagnostics and one prevalidated max-index argument.
    def strip_histogram(text):
        return text.replace('#include "engine/frame_histogram.h"\n','').replace(function(text,'recordFrameTiming('),'<frame diagnostic>\n').replace(
            'gVertexReuse.Build(idx.data(),idx.size(),(uint16_t)maxVi)',
            'gVertexReuse.Build(idx.data(),idx.size())')
    assert candidate.count('gVertexReuse.Build(idx.data(),idx.size(),(uint16_t)maxVi)')==1
    normalized_candidate=strip_histogram(candidate)
    if a.expected_banner:
        before_label='r27 performance campaign 0.77.0-rc1'
        old_statement='std::printf("00 process started ['+before_label+']\\n");'
        new_statement='std::printf("00 process started ['+a.expected_banner+']\\n");'
        assert candidate.count(new_statement)==1 and baseline.count(old_statement)==1
        normalized_candidate=normalized_candidate.replace(new_statement,old_statement)
    assert strip_histogram(baseline)==normalized_candidate,'Unexpected input/audio/timing/render/loading changes'
    renderer={}
    replay=a.geometry_source.read_text(encoding='utf-8').split('namespace now {',1)[1]
    for marker in ['fillRawTransform(','sameDrawState(','beginDrawVertices(','drawBatch(','triangulate(',
                   'makeRV(','drawUI(','draw3D(','runPushBuffer(']:
        code=function(candidate,marker)
        expected=function(baseline,marker)
        if marker=='runPushBuffer(':
            expected=expected.replace('gVertexReuse.Build(idx.data(),idx.size())',
                'gVertexReuse.Build(idx.data(),idx.size(),(uint16_t)maxVi)')
        assert code==expected and code in replay,marker
        renderer[marker]=sha(code.encode())
    manifest=json.loads((a.preserved/'SHA256.json').read_text(encoding='utf-8-sig'))
    for name,row in manifest.items():
        data=(a.preserved/name).read_bytes()
        assert len(data)==row['bytes'] and sha(data)==row['sha256'],name
    changes=[]
    for rel in changed:
        previous=(old/rel).read_text(encoding='utf-8-sig').splitlines(True) if rel in before else []
        current=(new/rel).read_text(encoding='utf-8-sig').splitlines(True)
        changes.extend(difflib.unified_diff(previous,current,'r27/'+rel,'locked60-development/'+rel))
    (a.out/'locked60_runtime_changes.diff').write_text(''.join(changes),encoding='utf-8')
    result={'passed':True,'baseline':'user-tested r27 /0.77.0-rc1','changed_or_added_runtime_files':changed,
        'unchanged_runtime_files':sum(before[k]==after[k] for k in before.keys()&after.keys()),'runtime_sha256':after,
        'protected_checkpoint_files_verified':manifest,'unchanged_renderer_and_bound_replay':renderer,
        'main_changes_confined_to_frame_histogram_and_prevalidated_index_max':not bool(a.expected_banner),
        'main_changes_confined_to_histogram_prevalidated_index_max_and_expected_banner':True,'switch_gameplay_verified':False,
        'expected_startup_banner':a.expected_banner,
        'limits':'Source integrity and replay binding; not hardware playtesting, complete feature coverage or Switch timing.'}
    (a.out/'locked60_source_audit.json').write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8')
    print(json.dumps({k:result[k] for k in ['passed','changed_or_added_runtime_files','unchanged_runtime_files','main_changes_confined_to_frame_histogram_and_prevalidated_index_max']}))

if __name__=='__main__':main()
