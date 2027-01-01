"""Guard against false roster, arena, percentile and hot-block claims in evidence."""
import argparse,json,sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from analyze_locked60_log import analyze
from analyze_block_profile import parse

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--log',type=Path,required=True);p.add_argument('--report',type=Path,required=True);a=p.parse_args()
    old,rows=analyze(a.log);confirmed,_=analyze(a.log,True)
    assert old['user_confirmed_scenario'] is None
    assert confirmed['user_confirmed_scenario']['characters']==['Tom']*4
    assert old['window_count']==105 and old['retained_frames']==15749
    assert len({r['swaps'] for r in rows})==105
    assert old['per_frame_p95_ms'] is None and old['per_frame_p99_ms'] is None
    assert old['actual_hot_block_trace_available'] is False
    assert old['primary_jit_target_ms']==6 and not old['fallback_target_selected']
    assert not old['new_performance_target_achieved']
    for swap,arena,jit in [('3450','Snow/Ice',16.252),('8700','Wild West',16.927),('14100','Ship',14.427)]:
        w=old['target_windows'][swap];assert w['arena']==arena and w['actual_r27']['jitMs']==jit
    def header(swap):return f'[block-profile] swaps={swap} samples=20 starts=22 cancelled=2 drops=1 clockReads=42 invalidLedger=0 crossedWindows=1 phaseTiming=1'
    def top(rank,eip,samples,own,nested):return f'[block-profile] top={rank} eip={eip:08X} samples={samples} guestOps=120 rawWallMs={own+nested:.6f} nestedMs={nested:.6f} ownMs={own:.6f}'
    synthetic='\n'.join([r'[file] OPEN D:\GFX\CABIN\CABIN.XMF -> handle=1',header(150),top(1,0x117b0,5,.12,.04),
        top(2,0x119f0,3,.08,.01),'[file] OPEN AUDMUSIC/HMFILES/COTTCLUB.XMH -> handle=2',header(300),
        top(1,0x117b0,4,.03,.09),'[file] OPEN GFX/SHIP/SHIP.XMF -> handle=3',header(450),top(1,0x11bd0,6,.2,0)])
    sample=parse(synthetic);assert sample['window_count']==3
    assert [w['resource_epoch'] for w in sample['windows']]==['Snow/Ice','front-end/unassigned','Ship']
    assert sample['totals']['samples']==60 and sample['totals']['drops']==3
    assert sample['resource_epoch_summaries']['Ship']['reported_top_blocks'][0]['eip']=='0x11bd0'
    assert sample['reported_top_block_aggregates'][0]['eip']=='0x11bd0'
    assert not sample['complete_block_histogram_exported']
    assert sum(r['reported_samples'] for r in sample['reported_top_block_aggregates'])<sample['totals']['samples']
    assert parse(a.log.read_text(encoding='utf-8-sig'))['window_count']==0
    result={'passed':True,'real_log_windows_checked':105,'real_log_frames_checked':15749,
        'roster_requires_explicit_user_confirmation':True,'no_invented_percentiles_or_hotspots':True,
        'synthetic_profile_arena_windows_checked':3,'nested_time_and_partial_top_rows_preserved':True,
        'switch_performance_improvement_measured':False}
    a.report.write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8');print(json.dumps(result))

if __name__=='__main__':main()
