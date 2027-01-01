# Tournaments in v0.93

Changes since `TOURNAMENT092.md`; everything else (model, scoring, save format)
is unchanged. A tournament saved by v0.92 resumes in v0.93 and vice versa.

## Names and descriptions

| Mode row | Description under the list |
|---|---|
| CLASSIC TOURNAMENT | THE ORIGINAL TOURNAMENT: FIRST TO 2, 3, 4, OR 5 WINS. |
| ELIMINATION TOURNAMENT | WIN EACH MATCH AND ADVANCE THROUGH THE BRACKET TO BECOME CHAMPION. |
| LEAGUE TOURNAMENT | EARN POINTS FROM MATCH RESULTS AND FINISH TOP OF THE STANDINGS. |

The page titles, hub subtitle and champion text use the same names. The time
limit without a limit reads UNLIMITED.

## Menus

- Mode page: the three modes (+ RESUME when a tournament is saved), no BACK row:
  the back button leaves, as on the original screens.
- Players and settings pages end with **CONTINUE**; the fighter cards end with
  **START TOURNAMENT**; Classic shows CPU DIFFICULTY and START TOURNAMENT.
- Tournament menu (X on the hub): SIMULATE THIS CPU MATCH, SIMULATE ALL CPU
  MATCHES, CONTROLLERS, SAVE AND EXIT, ABANDON TOURNAMENT (the central BACK row is
  gone; the back button returns to the hub).
- Original motion, measured on FIGHT SETTINGS: the newly selected row grows from
  100 % to 115 % in 7 frames while the previous one shrinks; the burst behind it
  breathes ±5 % over 40 frames. Original sounds (cursor 5, select/change 0x13,
  back 1) on every action.
- Backdrop follows the main menu: BG1 (blue) or BG2 (red) by the progression
  flag the original menus use.
- Roster: the CPU fighter rule is one centred line under START TOURNAMENT; the
  select hint reads SELECT on that row.

## Arena names

The next-match screen, the hub and the logs use the arena titles from the game's
own title art (LEVEL.xmf): A FRIDGE TOO FAR, HAUNTED MOUSE, SCRAP YARD SCRAPE UP,
THAT SINKING FELINE, SNOW FIGHT, LUNCHEONS AND DRAGONS, PAWS, TOWERING INFURNO,
FRANKENMOUSE, UNFURGIVEN, RAGING MOUSE, CIAO MEOW, SOME LIKE IT HOTTER. The fandom
wiki spells two differently ("Towering Inferno", "Unfurgivin"); the game art and
the RetroAchievements set use the spellings above.

## Colours in the match

A fighter's identification in the original game follows its team setting (slot in
Melee, side in Team/Tag): the number marker over the head, the 1P..4P label, the
portrait ring and the health and berserk frames. For a tournament match these now
show the colour the entrant has on the bracket / table (any of the 32):

| Element | Original source | v0.93 |
|---|---|---|
| Marker (number + arrow) | RGB table 0x174C74 → SHADOW model vertex colours at match build (0x3D960) | table set before the match is built |
| 1P..4P label | tint table 0x178A38 | table set before the match is built |
| Ring, health frame, berserk frame | per-team OSD.xmf textures | rewritten in guest memory when the match starts |

A colour that is one of the four originals uses that original art unchanged; any
other colour recolours only the pixels that differ between the four original team
variants (gold trim, highlights and the shared inner fill stay). Everything is
restored when the game returns to the front end — only where the bytes written are
still there — so Quick Game, Challenge and Classic keep the original colours.

## After a match

Leaving a tournament match (QUIT & SAVE or CONTINUE) opens the bracket (Elimination)
or the league table (League) on the first front-end frame; the main menu is no
longer shown in between.

## PURRFECT on UNFAIR

UNFAIR scales health (human 75, CPU 125 in a human-vs-CPU match). The original
PURRFECT test compares each winner's health with 100, so a human could never score
PURRFECT on UNFAIR, and a CPU scored it after losing up to 25. The test now compares
with the fighter's own maximum (identical at 100). Simulated CPU-vs-CPU results are
not affected.
