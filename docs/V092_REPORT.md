# WOTW-NX v0.92.0 — power bar, tournament polish, sounds and logging

v0.91.0 (tag `v0.91.0-rc`) is the starting point; its gameplay, JIT, deko3d
renderer with the GLES rollback, CPU levels, pairing, layouts, Challenge, profiles,
saves and tournament model run through the same code. v0.92 answers the v0.91
hardware test. **Nothing in this report was measured on a Switch**: results come
from the deterministic qemu harness (the production runtime built for aarch64
Linux, with a software model of deko3d and, where stated, the real deko3d library
in debug mode), host unit tests and offline analysis. The questions only the
hardware can answer are in section 7 and in the single session
`V092_HARDWARE_TEST.md`.

## 1. Reported problems

| Report | Root cause | Change | Status |
|---|---|---|---|
| Power bar still broken (photos 2, 3) | The held-item bar is POWE (frame) + POWF (fill), 64×8 DXT1, one level. deko3d 0.5.0 chooses the block height of a block-linear image from 1.5 × its height: for images 6–8 rows high that is 2 GOBs (16 rows). The copy engine writes level 0 with that block height, but the texture unit always shrinks the block height of every level, level 0 included, to fit the level (1 GOB for 8 rows). Writer and reader disagree: of the bar's four 16-texel columns the first reads correctly, the second and fourth read memory that was never written and the third shows texels 16–31 — exactly the `[ok][garbage][continuation][garbage]` pattern in the photos. v0.91's mip/alignment changes could not help (the image has one level). | Every block-linear image gets a tile height both units agree on (`dk_tiles.h`, `DkImageFlags_CustomTileSize`). It changes **only** images 6, 7 and 8 rows high; every other size keeps deko3d's choice. | Fixed in the model: the harness now models GOB layouts (writer block height ≠ reader block height) and reproduces the photographed pattern without the fix, a clean bar with it (`docs/V092_POWERBAR_MODEL.png` shows the same address model with a synthetic image). Unit test: 4096 heights checked, only 6–8 change; old layout 384 of 512 texels wrong, new 0. Real deko3d debug library: 0 errors. **Needs the hardware look.** |
| No menu sounds in Elimination / Points | The tournament screens are drawn by the port, not by the original menus, so the original sound calls never happened. | The original front-end sound routine (0x705E0, the game's own cursor, change/select and back sounds — "same as the original game") is called from the game thread at the end of a frame for every cursor move, value change, new screen, back and refused action. | Fixed in the harness: the routine runs with the original sound ids (5 cursor, 0x13 select/change, 1 back) on every input (`[fe-sound]` lines); the launch path is unaffected. **Needs the hardware listen.** |
| Arena named before a match ≠ arena played (photos 1/2, 4/5) | The arena names were read from the original name table in *string* order; the table at 0x1699A8 is indexed by arena id (the .TEC order: Kitchen, Haunted House, Scrapyard, Ship, …). | Names come from the game's own id-ordered table (validated, with a static fallback). | Fixed (harness: the named arena is the level loaded, e.g. Scrapyard → `SCRAP`). |
| Random characters/maps not really random | (1) The random CPU fighters were drawn once per *session* and reused by every later tournament. (2) Arena and simulated results came from xorshift seeded with `seed ^ f(match)`; xorshift is linear over GF(2), so different tournaments produced the same pattern of picks (XOR-shifted). The seeds came from the system tick and frame counter only. | New random CPU picks for every tournament; the session seed comes from the console's random source (`randomGet64`) through splitmix64; per-match choices use a non-linear hash (lowbias32) of seed, match, game and result serial; random arenas never repeat back to back. | Fixed (unit tests: 60 seed pairs independent, 2640 arena picks uniform over 11 arenas with 0 back-to-back repeats; harness `t92_random`: two RANDOM tournaments in one session drew MONSTER JERRY, TYKE, NIBBLES, BUTCH, ROBOT CAT, EAGLE, DUCKLING and then LION, TYKE, JERRY, MONSTER JERRY, SPIKE, BUTCH, DUCKLING). |
| Tag/Team: second portrait covers the first | Portraits were drawn in member order (the second on top). | The first member is drawn last (in front) on bracket panels, the winner panel, standings and the champion screen. | Fixed (harness captures). |
| "Points" → "League" | — | Renamed everywhere (menus, hub, champion, guides); the save format is unchanged (v0.91 reads v0.92 tournaments and vice versa). | Done. |
| League ends with a line of text | — | League victory screen like Elimination's: gold burst, cup, laurels, champion panel with portrait, final points and record, 2nd and 3rd on medal panels; L/R then shows the final standings (and the playoff bracket when one decided the title). | Done (harness captures). |
| EXTREME / UNFAIR not red in the tournament settings | — | Shown in the main menu's red (the game's colour code 2) in the Classic and tournament settings. | Done. |
| CPU skin shown but cannot be changed; CPU options limited | CPU cards only followed the CPU-FIGHTERS rule. | CPU cards are edited like a player's: fighter (except with SAME CHARACTER), skin, colour, team, name. RANDOM only sets each CPU's starting fighter and skin; X re-rolls one card. | Fixed (harness: chosen CPU costumes reach the original slot records, e.g. `costumes=2/1/0/0`). |
| Menu style (latest request) | The v0.91 list screens used framed panels and the narrow lettering of the v0.80 host menus. | The tournament list screens (mode, classic, players, settings, menu, replace/abandon confirmations, START TOURNAMENT) and the SAVE PROFILES / OPTIONS menus now use the original FIGHT SETTINGS layout, measured from the original screen: centred title, centred LABEL:VALUE rows (label in the font's gold, value in orange), selected row 15 % larger on the blue SPRK burst, a blank row before the buttons, back hint bottom-left and select hint bottom-right. | Done; the rebuilt FIGHT SETTINGS screen matches the original within ±1 % in every text width and position (section 4). |
| SaltyNX FPS counter | See section 3. | Frame-rate and frame-time summaries in the log. | Log-based (SaltyNX not possible, section 3). |
| Logs | The gameplay log stays in RAM during play (no SD writes in a match) and was only written on a clean ZL+ZR+Plus exit; a session ended from the HOME menu lost it. | The log is written at safe points: when a match ends, every 30 s in menus, when HOME is pressed and when the software is closed from HOME (the exit is held, max. 15 s, until the log is saved). | Fixed in the harness model (checkpoint ordering unit test, harness checkpoints). **Needs the HOME-close check.** |
| Setup-WOTW.exe for the latest version | No Windows compiler is available in this environment. | The released v0.81 installer program (unchanged code) with new data: v0.92 runtime, settings and guide, their checksums, three retired development entries of its runtime table replaced by v0.92 / v0.91 / v0.90 (so it also upgrades v0.90/v0.91 installations), version 0.92.0. See section 5. | Built and checked offline; **not executed on Windows**. |

## 2. Other details

- Team portraits, League rename and victory screen: `docs/TOURNAMENT092.md`.
- The arena is now remembered across matches only within a session: after
  RESUME the first arena may equal the last one played before saving.
- The CPU-FIGHTERS help line follows the chosen mode (random / choose / same).

## 3. Frame rate: SaltyNX and the new log lines

SaltyNX's FPS counter (used by Status Monitor / FPSLocker) works by hooking the
graphics present call (NVN, EGL or Vulkan) of a *retail game's* dynamically linked
modules. WOTW-NX is a homebrew NRO started through hbloader: everything, including
the graphics code, is statically linked, and the default renderer submits frames
through deko3d's own command path, not NVN. As far as I can determine there is no
call SaltyNX could hook, and feeding its shared memory directly would rely on an
undocumented interface that cannot be verified here. So SaltyNX cannot show the
game's FPS. Status Monitor still shows CPU/GPU/RAM load and clocks without it.

Instead the log measures the frame rate itself (swap to swap, the frames the
display actually receives):

```
[segment-perf] kind=match end=match-end swaps=1470 seconds=24.5 avgFps=60.00 low1Fps=59.9 low5Fps=59.9
  p50Ms=16.70 p95Ms=16.70 p99Ms=16.70 maxMs=16.7 over33ms=0 over50ms=0 over100ms=0
  mode=docked arena=THE_LAB fighters=2 fromSwap=2506
[log] checkpoint 2 reason=match-end savedBytes=75168 receivedBytes=117470
```

one line per match, per menu stretch and per long loading stretch: average FPS,
1 % and 5 % lows, median/95th/99th percentile frame times, the longest frame,
counts of frames over 33/50/100 ms, docked/handheld, arena and fighter count. The
existing `[perf]`, `[clocks]`, `[display]` and `[frame-distribution]` lines are
unchanged. (The example is from the harness, whose clock is a virtual 60 Hz, so
its figures are exactly 60; on the console these lines give the real lows.)

## 4. Menu style measurements (1280×720 layout units)

From the original FIGHT SETTINGS screen (the game's own rendering in the harness)
and the same screen rebuilt with the new menu code:

| Item | Original (w × h) | v0.92 rebuild |
|---|---|---|
| FIGHT SETTINGS (title) | 582.7 × 34.0 at y 109 | 583.3 × 33.3 |
| TIME:90 | 221.3 × 25.3 at y 217 | 220.7 × 25.3 |
| ROUNDS:3 | 265.3 × 26.0 | 265.3 × 26.0 |
| DIFFICULTY:MEDIUM (selected) | 637.3 × 29.3 | 634.7 × 30.0 |
| VIBRATION:ON | 409.3 × 26.0 | 407.3 × 25.3 |
| PLAYER MARKERS:ON | 572.0 × 25.3 | 576.0 × 26.0 |
| CONFIRM | 249.3 × 24.7 at y 519 | 248.0 × 25.3 |
| CANCEL / SELECT hints | 151.3 / 131.3 × 18.7 at y 634 | 150.7 / 131.3 × 18.7 |

Letters are 1.36 × their glyph cell wide and 0.96 × high (the game lays out
640×480 and stretches it to 16:9), rows 50.25 apart, the selected row 1.15 ×, the
blue flare ~180 units past the text on each side. Long lists (SAME CHARACTER
settings, 9 rows) tighten the spacing down to 0.7 × so every row stays on screen.

## 5. Setup-WOTW.exe

`tools/patch_windows_setup.py` takes the released v0.81 `Setup-WOTW.exe`
(SHA-256 `9cb6bee5…`), whose program code is the v0.81 build of
`tools/windows_setup` — identical to today's sources apart from the generated
runtime table, payload checksums and version resource — and replaces only data:

- RCDATA 201/202/203 (embedded runtime, `wotw.ini`, `INSTALL.md`) and the three
  checksums the installer verifies them against;
- three retired development entries of its 18-entry runtime table with the
  v0.92, v0.91 and v0.90 runtimes (both layouts);
- the version resource (0.81.0 → 0.92.0).

The resource section is rebuilt at the same address; the relocation section,
the last one, moves behind it unchanged. The tool then re-reads the result and
verifies: payload and checksums; every other byte of `.text`, `.rdata`, `.data`,
`.pdata`, `.tls`, `.reloc` identical to the base (only the listed constants
differ in `.rdata`); the embedded runtime and its Switch mapping accepted by the
patched table; v0.80, v0.81, v0.90, v0.91 and v0.92 runtimes recognised for
upgrades. `llvm-readobj` parses headers, sections, resources and relocations.

The install logic itself was run on Linux (`tests/v092_setup_core_test.py`: the
portable installer core compiled with the runtime table and payload extracted
*from the patched executable*): fresh installs in both layouts (453 asset files),
an upgrade of a v0.91 installation (runtime replaced; `wotw.ini`, `_PROFILES`,
`_SAVES` kept) and a verify-only run all pass. The Windows GUI program itself was
not executed (no Windows here). The installer sources were updated to the same
data (`installer_payload.h` checksums, `setup.rc` version; `runtime_controls.h`
lists every registered runtime, a superset of the executable's 18 entries), so a
normal Windows rebuild (`tools/build_windows_setup.py`) produces an equivalent
installer.

## 6. Validation (harness / host — not hardware)

Records: `validation/v092-*.json`. All numbers come from the deterministic qemu
harness (the production runtime built for aarch64 Linux) or host tests.

**Host unit tests** (ASan + UBSan): the v0.91 tournament model suite with the new
hashing, the v0.90 model, `v092_tests` (block-linear tile agreement for heights
1–4096, randomness, arena choice, log checkpoints) and `v092_host_menu_tests` (the
production SAVE PROFILES / OPTIONS menus over the installed game files) — all pass.

**Harness suite** (33 scenarios, software deko3d model, 1080p unless noted; every
run: no crash, no deko3d error, 0 tournament warnings):

| Scenario | What it shows | Result |
|---|---|---|
| Two RANDOM tournaments (new) | new CPU fighters for the second tournament in the same session | pass |
| Menu pages (new) | profiles → mode → classic (EXTREME/UNFAIR red) → players → settings (SAME CHARACTER, 9 rows) → fighters → START → bracket → SAVE AND EXIT → RESUME → replace confirmation → new tournament → menu → abandon | pass, every page captured in the original style |
| Elimination 8, CPU cards, Tag, League | sounds on every input (`[fe-sound]`), changed CPU skin/fighter reach the match, team portraits, League simulated to the champion screen and standings | pass |
| Arena names | 18 launched matches across the suite: the arena named on the next-match screen is the level loaded every time (e.g. THE LAB → `GFX\LAB`, THE BEACH → `GFX\ISLAND`) | 18 / 18 |
| v0.91 flows | elimination, KO, draw → series, team, tag, names, skins, classic, league, 32-roster, watched CPU match | pass |
| Resume fixtures | FFA playoff, team playoff, 32 bracket, hot-seat final, series | pass |
| Music through menus | 4 s blocking controller applet: `drained=0 holds=73` | pass (model) |
| 720p | 32-bracket at 1280×720 | pass |
| Gameplay regressions | Ice 4P, Desert 4P, Challenge win, Quick Game result, dock switching | pass |
| Block-linear model (`HARNESS_DK_GOB=1`) | Ice, Desert, Quick Game: 14 of 14 captures pixel-identical to the linear model; power-bar scenario: whole bar with the fix, the photographed gaps without it (`HARNESS_DK_NO_TILEFIX=1`) | pass |

**Real deko3d debug library** (all parameter/state checks): menu pages,
elimination, CPU cards, league, tag, Ice 4P, dock switching — **0 deko3d errors or
warnings**.

**Layout patch**: the four face-button instructions of the final NRO
(0x57A4C, 0x57A54, 0x57A68, 0x57A88: Switch B, A, X, Y bit extracts) were located
with `tools/find_face_patches.py`, checked by disassembly and registered; the
PlayStation layout swaps A/B and X/Y exactly as in v0.91. (The unicorn-based
controls test could not be installed offline.)

**Setup**: section 5 (core install test 4/4; Windows program not executed).
**Manual migration** (`migrate_install.py`, both layouts, legacy and current
folders, failure and rollback cases): pass.

## 7. Hardware-only questions

1. The power bar on the real GPU (the fix follows from deko3d's layout code and
   the model reproduces the photographed pattern, but only the console can show it).
2. Menu sounds audible and at the original volume on the tournament screens.
3. Look and legibility of the original-style menus at 720p and on a TV.
4. The HOME-close path: the software exits within ~15 s and the log contains the
   `close-requested` checkpoint.
5. `[segment-perf]` figures docked and handheld (first real FPS lows).
6. Setup-WOTW.exe on Windows (same window and steps as v0.81).

## 8. Checkpoints

Git tags: `v0.91.0-rc` (start), `v0.92-m1-fixes` (fixes of section 1 except the
menu style), `v0.92-m2-menu-style` (menu style, host menus, setup data patcher and
tests), `v0.92.0-rc` (this candidate). A history bundle with all tags is part of
the delivery; nothing earlier was overwritten.
