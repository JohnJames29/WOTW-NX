#!/bin/bash
# tour_suite.sh <elfdir> <tag> [ini]: tournament scenarios on one build.
B=$1; T=$2; INI=${3:-/home/claude/game/wotw.ini}; O=/home/claude/runs/tours_$T; mkdir -p $O
run(){ WOTW_INI=$INI /home/claude/harness-tools/run.sh $B/wotw_harness.elf $O/$1 /home/claude/scen/$1.txt > $O/$1.log 2>&1; }
for s in tour_elim4 tour_elim4b tour_points2 tour_elim8w tour_pause tour_save quick_end2; do run $s; done
SAVES_FROM=$O/tour_save/sdmc/switch/wotw_nx run tour_resume
for s in tour_elim4 tour_elim4b tour_points2 tour_elim8w tour_pause tour_save quick_end2 tour_resume; do
  echo "$s $(cat $O/$s.log | tr '\n' ' ') $(grep -h '\[tournament\]' $O/$s/game.log | grep -c .) $(grep -h '\[tournament\]' $O/$s/game.log | grep -o 'finished champion=.*\|abandoned$\|WARNING.*' | tr '\n' ';')" >> $O/summary.txt
done
echo done >> $O/summary.txt
