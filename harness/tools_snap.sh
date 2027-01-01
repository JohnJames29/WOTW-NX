#!/bin/bash
# snap.sh <builddir> <tag>: freeze a built harness ELF (+syms) under build/elf/<tag>/ so later builds never touch a running image.
B=$1; T=/home/claude/build/elf/$2
mkdir -p $T && cp $B/wotw_harness.elf $T/ && rm -f $T/syms.txt && echo $T
