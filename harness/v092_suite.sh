#!/bin/bash
# v092_suite.sh <elfdir> <tag>: v0.92 + v0.91 tournament scenarios, gameplay regressions and
# block-linear (HARNESS_DK_GOB) comparisons on one build. Scenarios: /home/claude/scen.
B=$1; T=$2; O=/home/claude/runs/v092_$T; mkdir -p $O; I=/home/claude/work/WOTW-NX/wotw.ini
S=/home/claude/scen; F=/home/claude/runs/fixtures
run(){ name=$1; scen=$2; shift 2; env "$@" WOTW_INI=$I timeout 3000 /home/claude/harness-tools/run.sh $B/wotw_harness.elf $O/$name $scen > $O/$name.log 2>&1; summ $name; }
summ(){ echo "$1 $(cat $O/$1.log | tr '\n' ' ') dkErrors=$(grep -h '\[dk\] ERROR\|\[dk\] warning\|dk-shim\] FATAL' $O/$1/game.log $O/$1/out.txt 2>/dev/null | wc -l) results=$(grep -h '\[tournament\] f=.* result match' $O/$1/game.log 2>/dev/null | wc -l) launches=$(grep -h 'launching match' $O/$1/game.log 2>/dev/null | wc -l) warnings=$(grep -h '\[tournament\].*WARNING' $O/$1/game.log 2>/dev/null | wc -l) pass=$(grep -c '23 PASS=1' $O/$1/game.log 2>/dev/null) crash=$(grep -h 'nv exit\|guest fault\|SIGSEGV\|abort' $O/$1/game.log $O/$1/err.txt 2>/dev/null | grep -v 'nv exit' | head -1)" >> $O/summary.txt; }
for s in t92_menus t92_random t92_elim8 t92_cpuskin t92_league t92_options t92_tag; do run $s $S/v092/$s.txt; done
for s in t91_elim8 t91_ko t91_draw t91_team t91_tag t91_names t91_skins t91_classic t91_league t91_roster32 t91_watch; do run $s $S/v091/$s.txt; done
for k in ffa teamplayoff elim32 hotseat series; do run r_$k $S/v091/t91_$k.txt SAVES_FROM=$F/$k; done
run t91_music $S/v091/t91_elim8.txt HARNESS_APPLET_MS=4000
run r_elim32_720 $S/v091/t91_elim32.txt SAVES_FROM=$F/elim32 HARNESS_DK_OUTPUT=720
for s in ice4 desert4 chal_win1 quick_end2 dock_ice; do run g_$s $S/$s.txt; done
for s in ice4 desert4 quick_end2; do run gob_$s $S/$s.txt HARNESS_DK_GOB=1; done
echo done >> $O/summary.txt
