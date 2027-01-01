"""Fail on unreviewed runtime changes relative to the retained r23 source."""
import argparse,difflib,hashlib,json
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
ALLOWED={'main.cpp','engine/x86_interp.cpp','engine/jit/jit_blocks.cpp','engine/jit/jit_emit.cpp',
 'engine/jit/jit_x87_inline.inc','runtime/platform/config.h','runtime/platform/config.cpp'}
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--baseline',type=Path,required=True);a=p.parse_args()
    changed=[];same=[];diff=[]
    for f in sorted((a.baseline/'source').rglob('*')):
        if not f.is_file():continue
        rel=f.relative_to(a.baseline/'source').as_posix();new=ROOT/'source'/rel
        assert new.is_file(),rel
        oldText=f.read_text(encoding='utf-8-sig');newText=new.read_text(encoding='utf-8-sig')
        if oldText!=newText:
            assert rel in ALLOWED,rel;changed.append(rel)
            diff+=list(difflib.unified_diff(oldText.splitlines(True),newText.splitlines(True),'r23/'+rel,'r24/'+rel))
        else:same.append(rel)
    added=[f.relative_to(ROOT/'source').as_posix() for f in (ROOT/'source').rglob('*') if f.is_file() and not (a.baseline/'source'/f.relative_to(ROOT/'source')).exists()]
    assert set(changed)==ALLOWED and added==['engine/frame_ledger.h'],(changed,added)
    original=(a.baseline/'source/main.cpp').read_text(encoding='utf-8-sig');current=(ROOT/'source/main.cpp').read_text()
    activation=original.split('case H_Swap:{',1)[1].split('gClockBoost.Poll();',1)[0]
    assert current.split('case H_Swap:{',1)[1].startswith(activation),'r23 RAM activation changed'
    report={'passed':True,'changed_runtime_files':changed,'added_runtime_files':added,'unchanged_runtime_file_count':len(same),
       'all_other_runtime_files_unchanged':True,'r23_first_swap_ram_activation_unchanged':True,
       'review_scope':'Wall attribution, sampled helper timing, optional FP statistics, configuration and banner. No other runtime files changed.'}
    (ROOT/'validation/r24_source_audit.json').write_text(json.dumps(report,indent=2)+'\n')
    (ROOT/'validation/r24_runtime_changes.diff').write_text(''.join(diff))
    print(json.dumps(report))
if __name__=='__main__':main()
