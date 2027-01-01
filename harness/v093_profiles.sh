#!/bin/bash
# v093_profiles.sh <elfdir> <tag>: profile create/select/rename in every slot, then Quick
# Game (controller applet). Checks the inline-keyboard lifetime model (nx_shim): no
# "[harness] FATAL", applet started with keyboardAlive=0, the match reached.
B=$1; T=$2; O=/home/claude/runs/v093p_$T; mkdir -p $O; I=/home/claude/work/WOTW-NX/wotw.ini
S=/home/claude/scen/v093; F=/home/claude/runs/fixtures/prof
run(){ name=$1; scen=$2; fix=$3; SAVES_FROM=$F/$fix HARNESS_DK_OUTPUT=720 WOTW_INI=$I timeout 1500 /home/claude/harness-tools/run.sh $B/wotw_harness.elf $O/$name $scen > $O/$name.log 2>&1
  L=$O/$name/game.log; E=$O/$name/err.txt
  echo "$name $(tr '\n' ' ' < $O/$name.log) fatal=$(grep -c 'harness\] FATAL' $E) kbLaunch=$(grep -c 'keyboard applet launched' $E) kbClose=$(grep -c 'keyboard applet closed' $E) applet=$(grep -c 'controllers-applet\] seq=.* begin' $L) appletKbAlive=$(grep -o 'controllers-applet\] seq=[0-9]* begin.*keyboardAlive=[01]' $L | grep -o 'keyboardAlive=[01]' | sort -u | tr '\n' ,) appletRc=$(grep -o 'controllers-applet\] seq=[0-9]* end rc=[0-9A-F]*' $L | grep -o 'rc=[0-9A-F]*' | sort -u | tr '\n' ,) selected=$(grep -o 'profiles\] selected slot=[0-9]' $L | tr '\n' ,) match=$(grep -c 'screen 16 -> 22\|screen 12 -> 22\|-> 22 ' $L) profiles=$(ls $O/$name/sdmc/switch/wotw_nx/_PROFILES | tr '\n' ,)" >> $O/summary.txt; }
for k in 1 2 3 4; do run create$k $S/t93_create$k.txt p$((k-1)); done
for k in 1 2 3 4; do run select$k $S/t93_select$k.txt p4; done
run rename $S/t93_rename.txt p1
echo done >> $O/summary.txt
