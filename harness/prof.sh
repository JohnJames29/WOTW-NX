#!/bin/bash
# prof.sh <elf-dir> <rundir> <steps> <from> <to> [harness args...]
B=$1; DIR=$2; STEPS=$3; FROM=$4; TO=$5; shift 5
export PATH=/opt/devkitpro/devkitA64/bin:$PATH
[ -f $B/syms.txt -a $B/syms.txt -nt $B/wotw_harness.elf ] || aarch64-none-elf-nm -S --defined-only $B/wotw_harness.elf | awk '$3 ~ /[tTwW]/ {print $1, $2, $4}' > $B/syms.txt
mkdir -p $DIR
QEMU_ARGS="-plugin /home/claude/tools/wotwprof.so,syms=$B/syms.txt,out=$DIR/prof.txt,from=$FROM,to=$TO,frames=$DIR/frameinsns.csv,jit=$DIR/jittb.txt${NATIVE:+,native=$DIR/nativetb.txt}" /home/claude/harness-tools/run.sh $B/wotw_harness.elf $DIR $STEPS --jit-map $DIR/jitmap.txt "$@"
