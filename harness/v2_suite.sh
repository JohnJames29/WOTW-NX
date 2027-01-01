#!/bin/bash
cd /home/claude; I=/home/claude/work/WOTW-NX/wotw.ini
for s in ice4 desert4 dock_ice tour_elim4b tour_points2 chal_win1 quick_end2; do
  WOTW_INI=$I timeout 3000 harness-tools/run.sh build/harnessV2/wotw_harness.elf runs/V2_$s scen/$s.txt > runs/V2_$s.log 2>&1
  echo "$s $(cat runs/V2_$s.log | tr '\n' ' ') errors=$(grep -h 'dk-real\] ERROR\|\[dk\] ERROR\|\[dk\] warning' runs/V2_$s/game.log runs/V2_$s/out.txt 2>/dev/null | wc -l) $(grep -h 'nv exit' runs/V2_$s/game.log runs/V2_$s/out.txt 2>/dev/null | head -1)" >> runs/v2_summary.txt
done
echo done >> runs/v2_summary.txt
