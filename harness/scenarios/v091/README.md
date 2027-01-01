# v0.91 harness scenarios

`harness/v091_suite.sh <harness-build-dir> <tag>` runs these (paths in the script
point at the original workspace layout: scenarios under `/home/claude/scen/v091`,
save fixtures under `/home/claude/runs/fixtures/<name>`). Save fixtures are a
harness-created profile (`_PROFILES`, `_SAVES`) with `tournament.dat` replaced by
`tests/tour_fixture.cpp <ffa|teamplayoff|elim32|hotseat> tournament.dat`; the
`series` fixture is the profile left by `t91_draw`.

Steps: see `harness/mkscript.py` (press/wait/capture/poke/dump/mashb/name/docked).
A capture records the frame *after* inputs scheduled on the same frame.
