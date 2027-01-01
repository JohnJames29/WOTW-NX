# WOTW-NX v0.93.0 — hardware feedback follow-up

v0.92.0 (tag `v0.92.0-rc`) is the starting point. v0.93 answers the v0.92 hardware
feedback and the follow-up list (15 items). **Nothing in this report was measured on
a Switch**: results come from the deterministic qemu harness (the production
runtime built for aarch64 Linux with a software model of deko3d and, where stated,
the real deko3d library in debug mode), host unit tests, static analysis of the
original XBE, and Wine on Linux for the Windows setup. Hardware-only questions are
in section 9 and in the single session `V093_HARDWARE_TEST.md`.

## 1. Item by item

| # | Item | Cause / approach | Status |
|---|---|---|---|
| 1 | Quick Game fatal after creating a profile (Atmosphère 2202-1044 in `am`) | The inline software keyboard (swkbd library applet) used to name the profile was never closed after the name was accepted; Quick Game then launched the controller applet while the keyboard applet was still alive. | The keyboard is closed as soon as a name is accepted or cancelled, on every error path and when the profile screen closes; the controller applet refuses to start (and closes it first) if a keyboard is still alive; both applets log begin/end with result codes and force a durable log checkpoint. The harness models the applet lifetime: **v0.92 reproduces the fatal, v0.93 passes all 9 profile scenarios** (create in 4 slots, select 4, rename; `keyboardAlive=0` at every controller applet). Consistent with the crash report; **needs the console to confirm.** |
| 2 | Much stronger EXTREME / UNFAIR CPU | EXTREME and UNFAIR shared one CPU (only UNFAIR's health/damage rule differed). | Separate tiers (section 3): faster reactions, blocking through the whole swing then counterattacking, whiff punishment, weapon/rage dodging, health-lead strategy, more aggressive use of stage objects, faster in-match adaptation. HARD and below unchanged. |
| 3 | CONTINUE / START TOURNAMENT | — | CONTINUE back on the players and settings pages, START TOURNAMENT on the roster and Classic; only the tournament menu's central BACK row removed. |
| 4 | Tournament and SAVE PROFILES layout | — | Original FIGHT SETTINGS proportions (title, LABEL:VALUE rows, 1100-unit text width, burst), descriptions one row under the list, roster note centred, hints in the corners. Section 6 captures. |
| 5 | 32 colours in the match | The game identifies fighters by team setting through a marker RGB table, a label tint table and per-team OSD textures. | Tournament matches show the bracket/table colour on markers, labels, rings, health and berserk frames; originals restored afterwards (`TOURNAMENT093.md`). Harness: orange (14) and blue (24) entrants show those colours in the match; original colours reuse the original art byte-for-byte. |
| 6 | Arena names | — | Titles from the game's own title art (13 arenas), used in Quick Game logs and tournaments; matches the RetroAchievements spelling (the fandom wiki differs in two names, see `TOURNAMENT093.md`). |
| 7 | Red/blue tournament backgrounds | — | Follows the main menu's theme flag (0x16A256: BG1 blue / BG2 red), also for SAVE PROFILES and OPTIONS. |
| 8 | Original animations and sounds | — | Row grow/shrink and burst breathing measured from FIGHT SETTINGS (7-frame grow to 115 %, ±5 % burst over 40 frames); original sound ids. |
| 9 | Return after a match | The hub was reopened only after the original main menu had faded in. | Bracket / league table opens on the first front-end frame (harness: f=3959, no main-menu frame). |
| 10 | Achievements | RetroAchievements set 21156 is a PS2 set; its conditions read PS2 memory. | 55 achievements (titles, descriptions, points) with an OPTIONS → ACHIEVEMENTS page, unlock pop-ups and per-profile progress. **27 conditions** are re-derived on the Xbox game and detected; **28 are listed as NOT TRACKED YET** (section 4). Icons are the game's own portraits and medals (no RetroAchievements badges copied). Switch system notifications are not available to homebrew, so the pop-up is in-game. |
| 11 | SaltyNX FPS (Status Monitor) with deko3d | SaltyNX only patches graphics calls of retail games; a homebrew NRO is never patched. | The runtime fills SaltyNX's FPS block itself through SaltyNX's documented service (section 5). Independent implementation (street-nx is GPL-3.0; nothing copied). `saltynx=0` turns it off. **Needs the console to confirm.** |
| 12 | Warning screen | — | The supplied image is shown for 3 s at startup, then the game's own loading screen (orange progress bar) replaces the blank blue screen. The image reads **"IF YOU BOUGHT THIS PORT, YOU GOT SCAMMED."** while your message said "…THIS GAME…"; the image was used unchanged — tell me if the text should be GAME. |
| 13 | Rare crash after creating a profile | Same mechanism as item 1 (keyboard applet left alive, next applet or exit while it runs). | Covered by the item 1 fix and its logs; no separate cause found. |
| 14 | Setup-WOTW.exe | v0.92's installer program rejected its own runtime ("Unsupported or incomplete NRO") because a runtime-size check compiled into a jump table was not reached by the data patch. | Rebuilt from source with a pinned toolchain (llvm-mingw clang 19.1.4), reproducible, version from the embedded runtime, schema-2 diagnostics (operation, check, expected/actual, payload hashes, no paths or user names). Section 7. |
| 15 | Final testing, packaging, deko3d performance | — | Section 8. The renderer's hot paths are unchanged except the once-per-match colour rewrite (≈ 1 ms scan, once) and the SaltyNX block update (a few stores per frame). |
| — | PURRFECT for the player on UNFAIR (reported during this work) | UNFAIR scales health to 75 (human) / 125 (CPU); the original PURRFECT check compares with 100. | Compared with the fighter's own maximum. Harness on UNFAIR: player 75/75 → PURRFECT; CPU 105/125 → no PURRFECT (it got one before). |

## 2. Startup

1. The warning image (1280×720, DXT1, built from `assets/startup_warning.jpg` by
   `tools/build_startup_warning.py`, deterministic) is presented immediately.
2. After at least 3 s the game's own `LOAD_ENB` loading screen with the black bar is
   drawn by the runtime until the guest's first frames arrive, so the blank blue
   frame the original showed between its loading screen and the legal text is
   covered (harness: frames b1/b2 identical, no blue frame).

## 3. CPU tiers

| | HARD (original) | EXTREME | UNFAIR |
|---|---|---|---|
| Visible-event delay | — (original AI) | 9 frames (was 12) | 6 frames |
| Defensive cooldown | — | 18 + 0..11 frames (was 24 + 0..14) | 12 + 0..7 |
| Guard chance bonus / cap | — | +6 % / 93 % | +12 % / 96 % |
| Pause between attacks | — | 14 + 0..9 frames (was 18 + 0..12) | 10 + 0..7 |
| Hold the block through a swing, then counterattack | — | yes (10-frame window) | yes (14-frame window) |
| Punish a missed attack in reach | — | yes | yes |
| Dodge instead of blocking weapons / rage | — | +10 % | +20 % |
| Strategy | — | ahead by 20+: spacing; behind by 20+: pressure | same |
| Stage objects (throw lanes) | — | cooldown 90 frames | also against open opponents, 60 frames |
| In-match learning rate / weight | — | 1/6, ×1.4 | 1/4, ×2.0 |
| Health / damage | 100 / 100 % | 100 / 100 % | CPU 125, human 75 (unchanged) |

The CPU still sees only what a player sees (no input reading, no forced
animations, no extra reach or damage) and never blocks with certainty.

Measurements (not a substitute for playing): a host sparring test (scripted
opponent, 1 200 swings per tier) — guarded hits legacy 89 %, EXTREME 96 %, UNFAIR
99 %; attacks thrown into an active swing 1 583 → 571 / 692; mean reaction 12.2 →
9.2 / 6.1 frames. Harness, 1 human (random button masher) vs CPU Lion, same input
for every build: time to KO the human — HARD 65 s, EXTREME 59 s (v0.92) → 45 s
(v0.93), UNFAIR 28 s (v0.92) → 32 s (v0.93; one sample each, within the masher's
variance). A masher is no test of a strong player; step 11 of the hardware session
asks for your judgement.

## 4. Achievements

- **OPTIONS** (hold L + R, press −) → **ACHIEVEMENTS**: 10 pages of 6, portrait or
  medal icon, title, description, points, LOCKED / UNLOCKED / NOT TRACKED YET; header
  *n OF 55 UNLOCKED — p OF 391 POINTS*.
- Pop-up: icon, ACHIEVEMENT UNLOCKED, title, description, points, 5 s, slides in at
  the top; front-end unlocks also play the original select sound.
- Progress: `_PROFILES/slotN/achievements.dat` (32 bytes, magic + version + bits +
  FNV-1a check, atomic write with `.previous`). A damaged file is ignored, never
  deleted. Existing progress (costume sets) is credited when a profile is loaded.
- **Detected (27)**: 1–9 Challenge completed with each character (hook on the
  original final-stage branch at 0x2DEAB, character in DL); 12 all nine; 13–18 all
  costumes of Tom/Jerry/Spike/Butch/Nibbles/Duckling (live table 0x16A1F8, not in
  the original's all-costumes mode); 41–49 Challenge within the time on Hard or
  above with unlimited time (in-match time from the Challenge menu choice to the
  final win — the RetroAchievements set may count time differently); 52 PURRFECT
  by a human; 55 four costumes in one round.
- **Not tracked yet (28)**: 10, 11, 19–40, 50, 51, 53, 54 need arena weapon kill
  causes, hazards, Tag switching, berserk and attack histories or boss states that
  are not yet decoded on the Xbox build. They are shown, locked, with that label;
  nothing is guessed.
- Harness: costume set → #13 unlocked, pop-up, file written, reloaded on the next
  boot (1/55); UNFAIR PURRFECT → #52.

## 5. SaltyNX / Status Monitor

At startup (and every 5 s until found) the runtime opens SaltyNX's named port
`SaltySD`, asks for the shared 4 KiB page (command 7), reuses or reserves an FPS
block (command 6) and ends the session (command 0). Each frame it writes the frame
times, resolution, `pluginActive` and API (deko3d reported as NVN, the GL renderer
as EGL); once a second the FPS and the average. Without SaltyNX every call returns at
once (`[saltynx] not installed`). Built from SaltyNX's documented interface; the
shared-block layout is the 174-byte prefix overlays read. Harness: the not-installed
path only. **Whether Status Monitor shows the FPS needs the console.**

## 6. Menus (harness captures, 720p)

SAVE PROFILES, TOURNAMENT (blue and red), CLASSIC, ELIMINATION players/settings
with CONTINUE, roster with START TOURNAMENT, hub, tournament menu without BACK,
replace/abandon confirmations, OPTIONS with ACHIEVEMENTS and the achievements page
were captured and checked against the original FIGHT SETTINGS capture (title
position, row pitch 50 units at up to five rows, label gold / value orange).

## 7. Setup-WOTW.exe

| Check | Result |
|---|---|
| Build | llvm-mingw clang 19.1.4, x86-64 PE, imports only Windows system DLLs + the Universal C Runtime (Windows 10+, or the UCRT update on 7/8.1); two builds byte-identical; no game files embedded. |
| CLI suite under Wine (`tests/windows_setup_tests.py`, 30+ invocations) | pass: both layouts, repeated runs, verify-only, earlier package upgrades, wrong/missing inputs rejected before any write, Unicode/space paths, GUI defaults, locked-font rollback (`tests/windows_lock_fixture.cpp`). |
| GUI under Wine + Xvfb (`tests/setup_gui_driver.cpp`, the real window, real button clicks) | Build PlayStation layout: complete. Build Switch layout: complete (461 files). Upgrade of a v0.92 folder: complete; profiles, saves and `wotw.ini` unchanged; NRO now v0.93. Missing `default.xbe`: "Setup failed" with a precise message, nothing written, diagnostics exported without paths. Screenshots in `validation/v093-setup-gui/`. |
| Output runtime | Code image identical to the registered v0.93 build for both layouts (sha256 of the code image: Switch `3b19f3d3…`, PlayStation `959a7f4a…`). |
| Manual migration (`migrate_install.py`) | 7 cases pass (both layouts, legacy and current folder, repeat, failure). |

**Wine is not Windows.** The program was not run on a Windows PC; window layout,
fonts and message boxes above are Wine's. Step 16 of the hardware session checks it.

## 8. Validation

Harness (build of the candidate source, 720p output; `harness/v093_suite.sh`,
`harness/v093_profiles.sh`), **38 runs, 0 crashes, 0 deko3d errors, 0 tournament
warnings, 0 applet faults**:

| Group | Runs | Result |
|---|---|---|
| Profiles + Quick Game controller applet (create in slots 1–4, select 1–4, rename) | 9 | pass: keyboard launched and closed in every create/rename, `keyboardAlive=0` and `rc=0` at every controller applet, match reached, all profiles kept |
| Tournament flows (Elimination 8 incl. result, CPU skins, League 11 results, Tag, Team, draw, series with and without fixture, 32-entrant resume, random picks) | 10 | pass; random CPU picks differ between two tournaments; colours applied at launch and restored on return in every completed match |
| Colours | 2 | entrants 14/24 → orange/blue in the match; original colours → original art; real deko3d library: same |
| PURRFECT / CPU tiers (UNFAIR player PURRFECT, UNFAIR and EXTREME vs masher) | 3 | player 75/75 → PURRFECT + achievement pop-up in the match; CPU 105/125 → none |
| Menus (all tournament pages, motion frames, red theme) and achievements page / pop-up / reload | 2 + 2 | pass (captures checked) |
| Gameplay regressions (Ice 4P, Desert 4P, Challenge win, Quick Game result, dock switching, block-linear model) | 6 | pass, no difference in behaviour (HARD and below use the original CPU) |
| Real deko3d library (debug, all checks): menus, Elimination 8, Ice 4P, colours | 4 | 0 errors / warnings |

Not exercised in the harness: the Challenge-complete achievements (the hook at
0x2DEAB is installed and its signature checked, but a full five-stage Challenge
could not be scripted reliably) and SaltyNX with SaltyNX present.


Unit tests: `tests/v093_tests.cpp` (menu motion, durable log ordering, CPU tiers)
with ASan/UBSan, `adaptive081_policy_tests`, `expert081_policy_tests`,
`v093_recolor_preview` (encoder round trip error 0.08). Layout patch: the four
face-button extracts of the final NRO (0x5F2C4, 0x5F2CC, 0x5F2E0, 0x5F300) located
with `tools/find_face_patches.py`, checked by disassembly and registered.

## 9. Hardware-only questions

1. Quick Game after creating a profile: no fatal (item 1).
2. Status Monitor shows the FPS with deko3d (item 11).
3. The colours in a real match, docked and handheld (item 5).
4. EXTREME / UNFAIR difficulty feel (item 2).
5. PURRFECT for the player on UNFAIR (it needs a round without being hit).
6. Warning + loading screen timing and look (item 12).
7. Setup-WOTW.exe on Windows (item 14).

## 10. Checkpoints

Git tags `v0.92.0-rc` (start) and `v0.93.0-rc` (this candidate); the history bundle
is part of the delivery; nothing earlier was overwritten.
