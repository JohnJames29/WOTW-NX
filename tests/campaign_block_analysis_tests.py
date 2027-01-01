"""Check that top-window profile summaries never become invented full frequencies."""
import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from analyze_block_profile import parse

sample='''[block-profile] ON gate=diagnostic-only
[block-profile] swaps=600 attribution=close-window starts=100 samples=90 cancelled=10 drops=2 clockReads=190 invalidLedger=0 crossedWindows=1
[block-profile] top=1 eip=000117B0 samples=30 guestOps=120 rawWallMs=1.500000 nestedMs=0.500000 ownMs=1.000000 minTicks=3 maxTicks=99
[block-profile] top=2 eip=00013430 samples=10 guestOps=30 rawWallMs=0.200000 nestedMs=0.100000 ownMs=0.100000 minTicks=3 maxTicks=99
[block-profile] swaps=1200 attribution=close-window starts=30 samples=25 cancelled=5 drops=1 clockReads=55 invalidLedger=0 crossedWindows=2
[block-profile] top=1 eip=000117B0 samples=12 guestOps=48 rawWallMs=0.900000 nestedMs=0.400000 ownMs=0.500000 lifetimeMinTicks=3 lifetimeMaxTicks=120
'''
r=parse(sample);assert r['window_count']==2 and r['totals']['samples']==115 and r['totals']['drops']==3
assert r['reported_top_block_aggregates'][0]['reported_own_ms']==1.5
assert r['reported_top_block_aggregates'][0]['reported_samples']==42
assert r['reported_top_block_aggregates'][1]['reported_samples']==10
assert not r['complete_block_histogram_exported']
assert parse('no profile data')['window_count']==0
try:parse('[block-profile] top=1 eip=123 samples=1 guestOps=1 rawWallMs=1 nestedMs=0 ownMs=1')
except ValueError:pass
else:raise AssertionError('Orphan profile row accepted')
print('{"passed":true,"window_and_top_row_checks":true,"no_unreported_frequency_inference":true}')
