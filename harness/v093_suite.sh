#!/bin/bash
# v093_suite.sh <elfdir> <tag> <lane>: v0.93 candidate regression (harness only).
# lane A: tournament flows + gameplay; lane B: v0.93 features; lane R: real deko3d library.
B=$1; T=$2; L=$3; O=/home/claude/runs/v093_$T; mkdir -p $O; I=/home/claude/work/WOTW-NX/wotw.ini
S=/home/claude/scen; F=/home/claude/runs/fixtures
run(){ name=$1; scen=$2; shift 2; env "$@" HARNESS_DK_OUTPUT=720 WOTW_INI=$I timeout 3000 /home/claude/harness-tools/run.sh $B/wotw_harness.elf $O/$name $scen > $O/$name.log 2>&1; summ $name; }
summ(){ G=$O/$1/game.log; E=$O/$1/err.txt; echo "$1 $(tr '\n' ' ' < $O/$1.log) dkErrors=$(grep -h '\[dk\] ERROR\|\[dk\] warning\|dk-shim\] FATAL' $G $O/$1/out.txt 2>/dev/null | wc -l) fatal=$(grep -c 'harness\] FATAL' $E 2>/dev/null) results=$(grep -h '\[tournament\] f=.* result match' $G 2>/dev/null | wc -l) launches=$(grep -h 'launching match' $G 2>/dev/null | wc -l) warnings=$(grep -h '\[tournament\].*WARNING' $G 2>/dev/null | wc -l) colours=$(grep -c 'player-colors\] f=.*HUD art recoloured' $G 2>/dev/null) restored=$(grep -c 'original colours back' $G 2>/dev/null) achievements=$(grep -c 'achievements\] f=.*unlocked' $G 2>/dev/null) purrfect=$(grep -h 'purrfect-check' $G 2>/dev/null | grep -o 'keep=[01]' | tr '\n' ,) crash=$(grep -h 'guest fault\|SIGSEGV\|abort' $G $E 2>/dev/null | head -1)" >> $O/summary.txt; }
if [ "$L" = A ]; then
  for s in t92_random t92_elim8 t92_cpuskin t92_league t92_tag; do run $s $S/v092/$s.txt; done
  for s in t91_draw t91_team t91_series; do run $s $S/v091/$s.txt; done
  run r_elim32 $S/v091/t91_elim32.txt SAVES_FROM=$F/elim32
  for s in ice4 desert4 chal_win1 quick_end2 dock_ice; do run g_$s $S/$s.txt; done
  run gob_ice4 $S/ice4.txt HARNESS_DK_GOB=1
fi
if [ "$L" = B ]; then
  run t93_menus $S/v093/t93_menus.txt
  run t93_colors $S/v093/t93_colors32.txt SAVES_FROM=$F/elim32c
  run t93_colors_orig $S/v093/t93_colors32.txt SAVES_FROM=$F/elim32
  run t93_ach $S/v093/t93_ach.txt SAVES_FROM=$F/elim32
  run t93_purrfect $S/v093/t93_purrfect4.txt SAVES_FROM=$F/ai4
  run t93_unfair $S/v093/t93_ai.txt SAVES_FROM=$F/ai4
  run t93_extreme $S/v093/t93_ai.txt SAVES_FROM=$F/ai3
  bash /home/claude/work/WOTW-NX/harness/v093_profiles.sh $B $T
fi
if [ "$L" = R ]; then
  run R_t93_menus $S/v093/t93_menus.txt
  run R_t92_elim8 $S/v092/t92_elim8.txt
  run R_ice4 $S/ice4.txt
  run R_colors $S/v093/t93_colors32.txt SAVES_FROM=$F/elim32c
fi
echo "done lane $L" >> $O/summary.txt
