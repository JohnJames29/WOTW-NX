#!/bin/bash
# Final profiles: v0.90 F2 ice4/desert4 (deko3d, wotw_dk.ini as the K-series), v0.81 desert4.
cd /home/claude
WOTW_INI=/home/claude/game/wotw_dk.ini HARNESS_DK_OUTPUT=720 harness-tools/prof.sh build/harnessF2 runs/prof_ice4_F2 scen/ice4.txt 3500 4100 > runs/prof_ice4_F2.log 2>&1
WOTW_INI=/home/claude/game/wotw_dk.ini HARNESS_DK_OUTPUT=720 harness-tools/prof.sh build/harnessF2 runs/prof_desert4_F2 scen/desert4.txt 3500 4100 > runs/prof_desert4_F2.log 2>&1
harness-tools/prof.sh build/harness081 runs/prof_desert4_v081 scen/desert4.txt 3500 4100 > runs/prof_desert4_v081.log 2>&1
echo done > runs/prof_suite.done
