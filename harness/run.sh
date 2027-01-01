#!/bin/bash
# run.sh <elf> <rundir> <steps-file> [extra harness args...]
# Each run gets a private SD card (fresh saves unless SAVES_FROM=<dir with _SAVES/_PROFILES>).
ELF=$1; DIR=$(realpath -m $2); STEPS=$3; shift 3
mkdir -p $DIR
FR=$(python3 /home/claude/harness-tools/mkscript.py $STEPS $DIR/script.txt | awk '{print $2}')
SD=$DIR/sdmc; APP=$SD/switch/wotw_nx
rm -rf $SD; mkdir -p $APP/_SAVES
ln -s /home/claude/game/game $APP/game
cp /home/claude/game/default.xbe /home/claude/game/control_style.json $APP/
cp ${WOTW_INI:-/home/claude/game/wotw.ini} $APP/wotw.ini
if [ -n "$SAVES_FROM" ]; then rm -rf $APP/_SAVES; cp -a $SAVES_FROM/_SAVES $SAVES_FROM/_PROFILES $APP/ 2>/dev/null; fi
START=$(date +%s)
${QEMU:-/home/claude/ext/qemu/build/qemu-aarch64} $QEMU_ARGS $ELF --sdmc $SD --script $DIR/script.txt --frames $((FR+2)) --captures $DIR --frame-log $DIR/frames.txt "$@" > $DIR/out.txt 2> $DIR/err.txt
echo rc=$? frames=$FR secs=$(( $(date +%s) - START ))
cp $APP/bulk_renderer.log $DIR/game.log 2>/dev/null
ls $DIR/*.ppm 2>/dev/null | sort -V | head -30 | xargs python3 /home/claude/harness-tools/grid.py $DIR/grid.png 2>/dev/null
