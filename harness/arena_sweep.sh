#!/bin/bash
# arena_sweep.sh <elfdir> <tag>: every arena with kernels on and off; frame-hash comparison.
B=$1; T=$2
for k in $(seq -w 0 13); do
  for v in on off; do
    ini=/home/claude/game/wotw_dk.ini; [ $v = off ] && ini=/home/claude/game/wotw_dk_nok.ini
    WOTW_INI=$ini HARNESS_DK_OUTPUT=720 /home/claude/harness-tools/run.sh $B/wotw_harness.elf /home/claude/runs/sweep_${T}/a${k}_$v /home/claude/scen/arena/a$k.txt > /home/claude/runs/sweep_${T}/a${k}_$v.log 2>&1
  done
  arena=$(grep -h 'screen 16 -> 22' /home/claude/runs/sweep_${T}/a${k}_on/game.log | head -1 | grep -o 'arena=[0-9]*')
  echo "a$k $arena $(python3 /home/claude/harness-tools/cmp_frames.py /home/claude/runs/sweep_${T}/a${k}_on/frames.txt /home/claude/runs/sweep_${T}/a${k}_off/frames.txt) rtt=$(grep -c '\[rtt\] target' /home/claude/runs/sweep_${T}/a${k}_on/game.log) $(cat /home/claude/runs/sweep_${T}/a${k}_on.log | tr '\n' ' ')" >> /home/claude/runs/sweep_${T}/summary.txt
done
echo done >> /home/claude/runs/sweep_${T}/summary.txt
