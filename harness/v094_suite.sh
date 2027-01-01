#!/bin/bash
# v094_suite.sh <elfdir> <tag> <lane>: v0.94 candidate regression (harness only).
# lanes A/B/R: the v0.93 lanes (tournaments + gameplay, v0.93 features, real deko3d);
# lane V: v0.94 - OPTIONS achievements row, gameplay achievements, keyboard text entry.
# lane F: FAST FINISH (follow-up report), see below.
# lanes W1/W2 (final v0.94.0 build): the stage achievements and the achievements without a
# v0.94 test, positive and negative scenarios (harness/scenarios/v095, see
# docs/ACHIEVEMENTS_CHECKLIST.md). HARNESS_KO_ASSIST picks which real blow ends a round (test
# scaffolding: the victim's health is lowered right before a matching original hit); the
# "human" of some scenarios is played by the original CPU logic after the match was read
# (poke +0x7074), and the hidden weapons are released with the original MAP DESTROYED flags.
# Fixture "hard": one profile with difficulty HARD (difficulty.dat), no tournament.
B=$1; T=$2; L=$3; O=/home/claude/runs/v094_$T; mkdir -p $O; I=/home/claude/work/WOTW-NX/wotw.ini
S=/home/claude/scen; F=/home/claude/runs/fixtures
if [ "$L" = W1 ] || [ "$L" = W2 ]; then
  W=/home/claude/work/WOTW-NX/harness/scenarios/v095; O=/home/claude/runs/v094_${T}_$L; mkdir -p $O
  w(){ name=$1; scen=$2; shift 2; env "$@" HARNESS_ACHLOG=1 SAVES_FROM=$F/hard HARNESS_DK_OUTPUT=720 WOTW_INI=$I timeout 2400 /home/claude/harness-tools/run.sh $B/wotw_harness.elf $O/$name $W/$scen > $O/$name.log 2>&1
    G=$O/$name/game.log; E=$O/$name/err.txt
    echo "$name $(tr '\n' ' ' < $O/$name.log) fatal=$(grep -c 'harness\] FATAL' $E 2>/dev/null) crash=$(grep -h 'guest fault\|SIGSEGV\|abort' $G $E 2>/dev/null | head -1 | cut -c1-80) unlocked=$(grep -o 'unlocked #[0-9]*' $G 2>/dev/null | grep -v '#[1-9]$\|#12$' | tr '\n' ,) assists=$(grep -c ko-assist $G 2>/dev/null)" >> $O/summary.txt; }
  if [ "$L" = W1 ]; then
    w sw_a0 t95_sw_a0.txt HARNESS_KO_ASSIST=caller=41B75:credited
    w sw_a1p t95_sw_a1_2p.txt HARNESS_KO_ASSIST=strike:item=5:chain=3
    w sw_a2 t95_sw_a2.txt HARNESS_KO_ASSIST=item=8
    w sw_a3 t95_sw_a3.txt HARNESS_KO_ASSIST=contact:item=5
    w sw_a4 t95_sw_a4.txt HARNESS_KO_ASSIST=caller=43CA1:credited
    w sw_a6 t95_sw_a6.txt HARNESS_KO_ASSIST=item=12
    w sw_a7 t95_sw_a7.txt HARNESS_KO_ASSIST=contact:item=6
    w sw_a8 t95_sw_a8.txt HARNESS_KO_ASSIST=item=9
    w sw_a9 t95_sw_a9.txt HARNESS_KO_ASSIST=item=8
    w sw_a11 t95_sw_a11.txt HARNESS_KO_ASSIST=caller=3FDE2:credited
    w map_pos t95_map.txt HARNESS_KO_ASSIST=byteam=0 HARNESS_KO_VICTIM=23
    w cost4 t95_cost4.txt
  else
    w sw_a0_nohid t95_sw_a0_nohid.txt HARNESS_KO_ASSIST=caller=41B75
    w neg_a5_first t95_sw_a5.txt HARNESS_KO_ASSIST=strike:item=11:chain=1
    w neg_a2_bare t95_sw_a2.txt HARNESS_KO_ASSIST=bare:by=0
    w neg_a7_blast t95_sw_a7.txt HARNESS_KO_ASSIST=caller=39205
    w neg_a0_item8 t95_sw_a0.txt HARNESS_KO_ASSIST=item=8:by=0
    w neg_a4_bare t95_sw_a4.txt HARNESS_KO_ASSIST=bare:by=0
    w neg_a11_bare t95_sw_a11.txt HARNESS_KO_ASSIST=bare:by=0
    w neg_a6_cpu t95_sw_a6.txt HARNESS_KO_ASSIST=item=12:by=1 HARNESS_KO_VICTIM=0
    w map_neg t95_map.txt HARNESS_KO_ASSIST=byteam=0:after=3000 HARNESS_KO_VICTIM=23
    w cost3b t95_cost3b.txt
    w cruisin t95_cruisin.txt HARNESS_KO_ASSIST=by=0
    w snow_neg t95_snowball.txt HARNESS_KO_ASSIST=bare:by=0
    w touche_neg t95_touche.txt HARNESS_KO_ASSIST=bare:by=0
  fi
  echo "done lane $L" >> $O/summary.txt; exit 0
fi
# lane F (follow-up): the original FAST FINISH (hold the confirm button after "No Humans Left!").
# The human is knocked out by HARNESS_KO_ASSIST (victim 0); ff_team / ff_ffa: Quick Game TEAM with
# you + CPU vs two CPUs and one fighter per team, held from 3190 (original rule, unchanged);
# ff_watch / ff_watch_none: a watched CPU-only League TEAM match (fixture qf_teamwatch, made by
# scenarios/v095/mkfix_teamwatch.py from teamplayoff), first knockout at ~2813, held from 3469
# or not held. Pass: [fast-finish] lines and health x0.992/frame only while held (ach-trace).
if [ "$L" = F ]; then
  W=/home/claude/work/WOTW-NX/harness/scenarios/v095; O=/home/claude/runs/v094_${T}_F; mkdir -p $O
  [ -d $F/qf_teamwatch ] || python3 $W/mkfix_teamwatch.py $F
  f(){ name=$1; scen=$2; fix=$3; shift 3; env "$@" HARNESS_ACHLOG=1 HARNESS_KO_ASSIST=after=60 HARNESS_KO_VICTIM=0 SAVES_FROM=$F/$fix HARNESS_DK_OUTPUT=720 WOTW_INI=$I timeout 2400 /home/claude/harness-tools/run.sh $B/wotw_harness.elf $O/$name $W/$scen > $O/$name.log 2>&1
    G=$O/$name/game.log; E=$O/$name/err.txt
    echo "$name $(tr '\n' ' ' < $O/$name.log) fatal=$(grep -c 'harness\] FATAL' $E 2>/dev/null) crash=$(grep -h 'guest fault\|SIGSEGV\|abort' $G $E 2>/dev/null | head -1 | cut -c1-80) fastfinish=$(grep -c '\[fast-finish\] f=.*spectator hold started' $G 2>/dev/null) won=$(grep -c 'round won' $G 2>/dev/null)" >> $O/summary.txt; }
  f ff_team t95_ff_team.txt hard; f ff_ffa t95_ff_ffa.txt hard
  f ff_watch t95_ff_watch.txt qf_teamwatch; f ff_watch_none t95_ff_watch_none.txt qf_teamwatch
  echo "done lane F" >> $O/summary.txt; exit 0
fi
if [ "$L" != V ]; then exec bash /home/claude/work/WOTW-NX/harness/v093_suite.sh "$B" "v094_$T" "$L"; fi
run(){ name=$1; scen=$2; shift 2; env "$@" HARNESS_DK_OUTPUT=720 WOTW_INI=$I timeout 1500 /home/claude/harness-tools/run.sh $B/wotw_harness.elf $O/$name $scen > $O/$name.log 2>&1
  G=$O/$name/game.log; E=$O/$name/err.txt
  echo "$name $(tr '\n' ' ' < $O/$name.log) fatal=$(grep -c 'harness\] FATAL' $E 2>/dev/null) unlocked=$(grep -o 'unlocked #[0-9]*' $G 2>/dev/null | tr '\n' ,) keyboard=$(grep -h 'keyboard ->\|keyboard canceled' $E 2>/dev/null | tr '\n' ' ') page=$(grep -c 'page opened from OPTIONS' $G 2>/dev/null) crash=$(grep -h 'guest fault\|SIGSEGV\|abort' $G $E 2>/dev/null | head -1)" >> $O/summary.txt; }
H="SAVES_FROM=$F/hard HARNESS_ACHLOG=1"
run ach_opts $S/v093/t94_ach_opts.txt SAVES_FROM=$F/elim32
for s in bossa2 fragile meow fear dynamic spin; do run $s $S/v094/t94_$s.txt $H; done
run kbcreate $S/v094/t94_kbcreate.txt SAVES_FROM=$F/prof/p0
run kbrename $S/v094/t94_kbrename.txt SAVES_FROM=$F/prof/p1
run kbtour $S/v094/t94_kbtour.txt
run boot $S/v094/t94_boot.txt
# progress already in a save: costume sets (fixture costume = a save the game itself wrote
# with Tom 5/5, Jerry 3/5, Spike 3/3 costumes; costume2 = the same save as profile 2 of 4;
# costume_after = after recognition, nothing must repeat), the ALL COSTUMES cheat flag, the
# League players line without ROUND ROBIN
run costume $S/v094/t94_costume.txt SAVES_FROM=$F/hard
run retro $S/v094/t94_retro.txt SAVES_FROM=$F/costume
run retro2 $S/v094/t94_retro2.txt SAVES_FROM=$F/costume2
run relaunch $S/v094/t94_retro.txt SAVES_FROM=$F/costume_after
run cheatcost $S/v094/t94_cheatcost.txt SAVES_FROM=$F/hard
run league_text $S/v094/t94_league_text.txt
echo "done lane V" >> $O/summary.txt
