#!/bin/bash
# v091_suite.sh <elfdir> <tag>: v0.91 tournament scenarios + gameplay regressions on one build.
B=$1; T=$2; O=/home/claude/runs/v091_$T; mkdir -p $O; I=/home/claude/work/WOTW-NX/wotw.ini
S=/home/claude/scen/v091; F=/home/claude/runs/fixtures
run(){ name=$1; shift; env "$@" WOTW_INI=$I timeout 3000 /home/claude/harness-tools/run.sh $B/wotw_harness.elf $O/$name $SCEN > $O/$name.log 2>&1; }
summ(){ echo "$1 $(cat $O/$1.log | tr '\n' ' ') dkErrors=$(grep -h '\[dk\] ERROR\|\[dk\] warning' $O/$1/game.log $O/$1/out.txt 2>/dev/null | wc -l) results=$(grep -h '\[tournament\] f=.* result match' $O/$1/game.log 2>/dev/null | wc -l) warnings=$(grep -h '\[tournament\].*WARNING' $O/$1/game.log 2>/dev/null | wc -l) crash=$(grep -h 'nv exit\|guest fault\|SIGSEGV\|abort' $O/$1/game.log $O/$1/err.txt 2>/dev/null | head -1)" >> $O/summary.txt; }
for s in t91_elim8 t91_ko t91_draw t91_team t91_tag t91_names t91_skins t91_classic t91_league t91_roster32 t91_watch; do SCEN=$S/$s.txt run $s; summ $s; done
for k in ffa teamplayoff elim32 hotseat series; do SCEN=$S/t91_$k.txt run r_$k SAVES_FROM=$F/$k; summ r_$k; done
SCEN=$S/t91_elim8.txt run t91_music HARNESS_APPLET_MS=4000; summ t91_music
SCEN=$S/t91_elim32.txt run r_elim32_720 SAVES_FROM=$F/elim32 HARNESS_DK_OUTPUT=720; summ r_elim32_720
for s in ice4 desert4 chal_win1 quick_end2 dock_ice; do SCEN=/home/claude/scen/$s.txt run g_$s; summ g_$s; done
echo done >> $O/summary.txt
