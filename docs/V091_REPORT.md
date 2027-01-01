# WOTW-NX v0.91.0 — tournament refinement and bug fixes

v0.90.0 (the hardware-tested baseline, tag `checkpoint-v090-hwtested-baseline`)
is the starting point. Everything it does — gameplay, JIT, deko3d renderer with the
GLES rollback, five CPU levels, pairing, layouts, Challenge, profiles, saves — runs
through the same code paths. v0.91 rebuilds the tournament modes as specified in
the *Tournament Refinement and Bug-Fix Brief* and fixes the reported audio and
rendering problems. **Nothing in this report was measured on a Switch**: all
results come from the deterministic qemu harness and host unit tests and are
labelled as such. The hardware-only questions are listed in section 6 and covered
by one session (`V091_HARDWARE_TEST.md`).

## 1. Reported bugs

| Report | Finding | Change | Status |
|---|---|---|---|
| Music stops deeper in tournament menus, silent after returning to the main menu, intermittent main-menu cut-outs; "missing sound" in custom tournaments | The threaded mixer let a music stream run dry while the game thread was stalled (the controller applet blocks the game for seconds; long loads do too). The game reads a starved stream as "song finished" (0x8B1AD/0x891E0 → Discontinuity + Flush) and stops the music; the stream status also lacked READY while starved, so it was never refilled. Sound effects were present in every harness tournament match (50–65 plays per match) — the reports match the music stopping. | Stream end is *held* (not drained) while the game thread is stalled; status reports READY/PLAYING/PAUSED/STARVED correctly; output restart after repeated idle waits. | Fixed in the harness (4 s blocking applet: `drained=0`, `holds=73`, music playing after the tournament and back on the main menu). Needs the hardware listen test. |
| Missing gold selection border around the yellow player slot | The original yellow panel (FE `MYEL`) has its frame and separator encoded in almost the same yellow as the fill. | The decoded copy of exactly that texture (recognised by its pixels) gets the gold frame and dark separator the other panels have. Game files untouched. | Fixed (harness capture of the Classic/Quick Game slot screen). |
| Duckling's eyes intermittently missing on the celebration screen | The eyes are separate triangles of the face texture (P8 64×16, two mip levels in the original). The renderer generated a full mip chain and sampled deep, blurred levels for the small eye triangles. | Textures keep the **original mip level count and the game's own mip data**; DXT2–5 colour blocks always decode in four-colour mode (was a decoder bug). | Fixed in the harness (eyes visible across the sequence with hardware-like LOD). "One good appearance ≠ fixed": step 2–3 of the hardware test repeats it. |
| Broken power bar | Hardware screenshots show 16-texel chunks and mixed textures on the small held-item bar (POWE/POWF/POWG); the harness renders it correctly. Most likely GPU-side texture memory/mip copies. | Original single-level textures, 256-byte aligned per-level staging, texture cache key includes the data address. | Mitigated; **hardware verification required**. |
| Brief "Fight Again" prompt, then automatic result dismissal | v0.90 shortened the original prompt's countdown so CPU matches would return. | Tournament result prompt: QUIT & SAVE / CONTINUE, countdown held until a fresh press. | Fixed (harness: prompt held 500+ frames, then the choice). |
| Missing human skin selection | v0.90 had no costume choice. | Fighter cards with the original unlocked skins and icons, for humans and (when chosen) CPUs. | Fixed (harness: costume ids reach the original slot records). |

## 2. Tournaments (see `TOURNAMENT091.md` for the rules)

- **Flow**: Classic / Elimination / Points → native Change Grip/Order immediately →
  players & match type (Melee, Team, Tag Team; 0–32 humans + CPUs, 2–32 fighters) →
  settings (CPU Easy…Unfair, time limit, arena, CPU-only watch/simulate, CPU
  fighters random/choose/same character with random or chosen skins) → fighter
  cards (4 per page, up to 8 pages) → bracket/standings → next-match screen →
  match → result prompt → champion. Classic: controller screen once, CPU
  difficulty, then the original screens and rules.
- **Presentation**: one 1024×1024 atlas built at first use from the installed
  FE/OSD/FONT art (11 portraits, 8 costume icons, gold/grey fonts, bursts, VS,
  medals, button icons, infinity) plus procedural panels, frames, glow, red X,
  trophy and laurels; one draw per texture run. Symmetrical bracket for 2–32
  (byes for top seeds), gold/grey paths, dimmed + red X losers, series badges,
  NEXT arrows/glow, WINNER panel only after the final, quarter/finals zoom views
  for 16/32. League: row panels with portraits, tags, `KO TW D P L PTS`, medals
  once points exist, 8 rows per page, playoff tags, playoff bracket view.
- **Names**: PLAYER n (participant order), CPU — TOM / CPU — TOM 1, 2 (per
  character), TEAM A…Z, AA…; optional renaming. During a tournament match the
  original "PLAYER n" (slot, fighter+7021) and team strings show these names.
- **Colours**: 32-colour palette (original slot colours first; CIELAB farthest-point
  selection, ≥ 38 ΔE from the backdrop, ≥ 27 ΔE apart); taken colours skipped;
  team colours shared per team and distinct between teams.
- **Matches**: every match is an original Quick Game match built by the original
  commit routine (0x25EB0) from the slot setup: melee 1v1 / FFA 3–4, team 2v2, tag
  2v2 (human port = slot type − 3). Humans sit in the slot of their assigned
  controller (melee/team) — hot-seat assignment is shown before each match. The
  commit result is verified against the plan before the match is launched.
- **Results**: original round-over sites are hooked: KO (0x45FED, winning team in
  BL), PURRFECT (0x45F38), time-up after the original average-health comparison
  (0x41F55, winner or 0x42 draw; the tie set is recomputed from the team records),
  and the round-over message (0x172F9) where a drawn round now ends a tournament
  match. One result per match is committed with a serial (duplicates rejected) and
  saved immediately; tiebreak games and playoffs run with no time limit.
- **Saves**: `tournament.dat` "TOR2" (variable length, FNV-1a, full validation,
  atomic with `.previous`); v0.90 "TOR1" converted once.

## 3. Other changes

- `[display]` log line on every output (re)build: mode, output size, swap interval 1
  (vsync to the 60 Hz display), clearly separate from the game's `[perf] fps`. The
  swap interval is now set explicitly (it was the deko3d default).
- Harness tools: blocking-applet model (`HARNESS_APPLET_MS`), hardware-like texture
  LOD and pixel probes, draw tagging, chunked memory dumps, save fixtures
  (`tests/tour_fixture.cpp`), host UI preview renderer (`tests/tour_ui_preview.cpp`).
- `tools/find_face_patches.py` locates the four face-button instructions for the
  layout patch (reproduces the registered v0.90 profile exactly).

## 4. Validation (harness / host — not hardware)

All numbers are from the deterministic qemu harness (the production runtime built
for aarch64 Linux) or host unit tests. Records: `validation/v091-*.json`.

**Host unit tests** (ASan + UBSan): the tournament model — brackets 2–32 with byes,
first-to-two series (duplicate commits rejected), league scoring incl. Purrfect,
FFA playoff replay among tied entrants, mini-elimination playoff with series,
playoff seeding/byes by standings, team/tag validation, names and palette, save
round trips (incl. a 32-entrant 496-match league), corruption and range rejection,
v0.90 migration, full simulations — all pass. Audio bridge tests pass (re-arm
status is now READY and never STARVED). v0.90 model tests pass.

**Harness scenarios** (software GPU model, 1080p unless noted; 0 tournament
warnings in every run):

| Scenario | What it shows | Result |
|---|---|---|
| Elimination 8, one match | mode → applet → players → settings → fighters → bracket → intro → match → time-up win → prompt held ~500 frames → CONTINUE → updated bracket | pass |
| KO / Purrfect | knockout and PURRFECT detected from the original sites, +3/+4 recorded | pass (B0 run; KO timing depends on the random CPU) |
| Draw → series | equal health at time up ends the match as a draw → series 0-0 → next game with no time limit (`FFFFFFFF`) → Purrfect KO → series 1-0 | pass |
| Team 2v2 / Tag 2v2 | 6 fighters, bye for the human team, CPU match simulated, 2v2 launches (tag ports 3/4), commit verified, draw → series | pass |
| Rename + CPU win | keyboard name "ACE" everywhere; in-match text "CPU - BUTCH WINS!"; champion screen; FINISH | pass |
| Skins + same character | costume ids written to the original slot records (2/2/…); same-character CPUs named CPU — JERRY 1/2/3 | pass |
| Classic | controller screen once, CPU difficulty, original tournament screens | pass |
| League | 0 humans, 5 CPUs, simulate, standings rows | pass |
| 32 fighters | 8 roster pages, bracket of 32, views, menu | pass |
| Watched CPU match | CPU-only match, host-answered prompt | pass |
| Resume fixtures | 3-way FFA playoff (no time limit), team-league mini elimination with bye, 32 bracket, human final needing 2 controllers, series resumed mid-way | pass |
| Music through menus | 4 s blocking controller applet: `drained=0 holds=73`, music stream playing after the match and on the main menu | pass (model) |
| 720p | bracket 32, cards and standings legible at 1280×720 | pass |
| Dock/undock | in tournament screens and in a match: output rebuilt, overlay redrawn | pass |
| Regressions | Ice 4P, Desert 4P, Challenge win, Quick Game result (original QUIT / FIGHT AGAIN kept), dock switching | pass |

**Real deko3d debug library** (all deko3d parameter/state checks on): the
tournament flows above (elimination, team, tag, names, skins, league, 32-roster,
watched match, classic, resume fixtures) and dock switching — **0 deko3d errors or
warnings**.

**Layout patch**: the four face-button instructions of the v0.91 NRO were located
with `tools/find_face_patches.py` (which reproduces the registered v0.90 profile
exactly) and registered; the patched code maps Xbox A/B/X/Y to Switch B/A/Y/X as
in v0.90 (checked by disassembly). The unicorn-based controls test could not be
run here (package unavailable offline).

**Not verified anywhere but hardware**: see section 6.

## 5. Engine facts and limits found

- The original Quick Game match path (front-end family 4) always ends after one
  round; the ROUNDS option is ignored there, so tournament rules are time limit +
  CPU level (documented, not offered).
- A drawn Quick Game round is replayed by the original; tournaments end the match
  on it so draw rules apply. With no time limit draws cannot happen (knockouts only).
- The engine runs at most four fighters: team matches are 2v2, a free-for-all is
  2–4 Melee fighters, team ties of three or four go to a mini elimination.
- Arenas 10 and 12 are excluded with CPUs (as the original arena screen does).
- Only skins unlocked in the save are offered.
- A dock switch can show the original "reconnect the controller" prompt during a
  match (v0.81/v0.90 behaviour, unchanged).

## 6. Hardware-only uncertainties

1. Music continuity through the controller screen, tournament menus and back to
   the main menu (harness model only).
2. Power bar appearance (mitigations only; root cause not reproduced off-device).
3. Duckling's eyes on repeated celebration screens.
4. UI readability on the real 720p screen and on a TV; first-open atlas time
   (SD card reads, < 1 s expected).
5. Frame rate on the 32-entrant bracket screens (light: about two draws per frame).
6. Tag Team control feel with human and CPU partners.
7. Inline keyboard for renaming over the tournament screens.

## 7. Checkpoints

Git tags: `checkpoint-v090-hwtested-baseline` (start), `v0.91-m1-audio-render-model`
(audio/rendering fixes, tournament model), `v0.91-m2-tournament-flow` (tournament
UI and integration), `v0.91.0-rc` (this candidate). Source tarballs for each are
kept separately in the build environment (no rolling overwrite).
