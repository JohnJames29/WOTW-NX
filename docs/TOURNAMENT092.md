# Tournaments in v0.92

Main menu **TOURNAMENT** opens the tournament menus. Everything is drawn with the
game's own artwork (portraits, costume icons, fonts, medals, backdrop) loaded from
your installed game files, plus a few shapes drawn by the program (panels, gold
frames, trophy, laurels, red X). No game art is stored in the program.

## Flow

1. **Choose a tournament**: CLASSIC, ELIMINATION, LEAGUE (and RESUME when a
   tournament is saved). (LEAGUE was called POINTS in v0.91.)
2. The **native Change Grip/Order** screen opens straight away (no extra prompt).
3. **Classic** → CPU difficulty (Easy, Medium, Hard, Extreme, Unfair) → the
   original tournament screens (first to 2, 3, 4 or 5 wins), unchanged.
4. **Elimination / League** → **Players and matches**: match type (Melee, Team,
   Tag Team), number of human players and CPU players (2–32 fighters in total).
5. **Tournament settings**: CPU difficulty, time limit (none / 60 / 90 / 120 s,
   the original options), arena (random, rotate, or one arena), CPU-only matches
   (simulate or watch), CPU fighters (random, choose, same character, with the
   same character's skins random or chosen). EXTREME and UNFAIR are shown in red,
   as on the main menu.
6. **Choose fighters**: four cards per page, up to 8 pages. Each card: fighter,
   skin, colour (Melee) or team and team colour (Team/Tag), optional name. CPU
   cards are edited exactly like a player's: with CPU FIGHTERS = RANDOM every CPU
   starts with a random fighter and skin that you can keep or change; with SAME
   CHARACTER the shared fighter is fixed but each CPU's skin can be changed.
   L/R (or ZL/ZR) moves between fighters; Up/Down picks a field; Left/Right changes
   it; Y renames; START TOURNAMENT (or +) starts. Back keeps every choice.
7. **Bracket / standings** (the hub) → **next match** screen (who uses which
   controller, the arena) → the original match → **result prompt** → back to the
   hub, until the **champion** screen.

All tournament screens play the original menu sounds (cursor, change, select,
back) through the game's own sound routine.

The list screens (steps 1, 3, 4, 5, the tournament menu and the confirmations)
use the original menus' style, as on the game's FIGHT SETTINGS screen: a centred
title, centred **LABEL:VALUE** rows (label in gold, value in orange; EXTREME and
UNFAIR in red), the selected row larger on the blue burst, the buttons after a
blank row, and the hints in the corners (back on the left, select on the right;
other buttons in between). Up/Down moves, Left/Right (or select) changes a value.

## Players, names and controllers

- Humans are **PLAYER 1, PLAYER 2, …** in participant order (not by controller).
- CPUs are **CPU — TOM**; several CPUs with the same character are **CPU — TOM 1,
  CPU — TOM 2, …** (per character, whatever the skin).
- Teams are **TEAM A … TEAM Z, TEAM AA …**.
- Renaming is optional (keyboard; upper-case letters, digits, a little
  punctuation, 15 characters; an empty name restores the default).
- Up to four controllers play at once; with more human players, controllers are
  **shared between matches** (hot-seat). The next-match screen shows which
  controller each human uses; if a match needs more controllers than are
  connected it asks for the controller screen first.
- Names, characters, skins, colours and teams are fixed at START and saved.

## Randomness

- Random CPU fighters, random arenas and simulated CPU results use the console's
  hardware random source. Each new tournament draws new random CPU fighters
  (they stay fixed while you edit one setup, and for the whole tournament).
- RANDOM arena never picks the same arena twice in a row (when more than one arena
  is allowed). The next-match screen names the arena that is actually loaded.

## Colours

32 entrant colours; the first four are the original slot colours (purple, red,
yellow, green). A colour taken by another fighter (or team) is skipped. Every
colour was checked against the dark blue backdrop and is used with gold text on a
dark outline; names and tags are always shown, so colour is never the only cue.

## Elimination

- Symmetrical bracket: half the field on each side, the final in the middle; the
  WINNER panel appears only after the final. 2–32 entrants (power-of-two bracket,
  **byes for the top seeds**). Humans are seeded first so they meet as late as
  possible.
- Gold lines show who advanced, grey lines who was eliminated; eliminated panels
  are dimmed with a red X. L/R switches views on 16- and 32-entrant brackets
  (full bracket, four quarters, finals).
- **Draw** (time up with equal health, see *Draws* below): the match becomes a
  **tiebreak series, first to two decisive wins**. The drawn game awards nothing;
  every series game has **no time limit**; further draws only add games. The
  series score is shown on the bracket and on the next-match screen.

## League

- Round robin (everyone meets everyone once).
- When the league is decided, the **victory screen** shows the cup, the League
  champion's panel with the final points line and the runners-up; L/R then pages
  through the final standings (and the playoff bracket if one decided the title).
- **KO win 3, timed win 2, draw 1, Purrfect +1** (only on a KO win with the
  original PURRFECT announcement, once per match), **loss 0**.
- PTS = 3×KO + 2×TW + D + P. KO / TW / D / L are mutually exclusive per match;
  a team result counts once for the team.
- Standings: row panels with portrait(s), name, human/CPU tag and
  `KO | TW | D | P | L | PTS`, eight rows per page (L/R pages).
- **Tie for first** (equal PTS, then equal P): a playoff that adds no statistics.
  Up to 4 tied entrants in Melee (or exactly 2 teams): one **free-for-all**; a draw
  replays it among those still tied. More than 4, or 3–4 teams (2v2 cannot hold
  three teams): a **mini elimination**; its draws become first-to-two series.
  All playoff matches have **no time limit**; regular matches keep the chosen limit.
- Proposed playoff seeding: tied entrants in standings order (PTS, P, KO, then
  entry order); byes go to the best placed; seeds 1 and 2 can only meet in the
  playoff final.

## Results

After every tournament match the original result screen shows **QUIT & SAVE**
and **CONTINUE** on the original QUIT / FIGHT AGAIN buttons (A / B on the
PlayStation layout, B / A on the Switch layout). It stays until you press one;
nothing is chosen automatically. The result is committed **once**, at the end of
the match, and saved immediately:
- **Continue** → the updated bracket / standings (or the champion);
- **Quit & Save** → the main menu; RESUME continues later and never replays a
  finished match.
Matches outside tournaments keep the original QUIT / FIGHT AGAIN. During a
tournament match the original "PLAYER n WINS!" text uses the tournament names.

## Draws

The original Quick Game replays a drawn round (time up with equal health)
until someone wins. In tournament matches a drawn round **ends the match as a
draw**, so the draw rules above apply. Draws need the time limit: with no time
limit (tiebreaks, playoffs) a match ends by knockout.

## Engine limits and unsupported setups

- One round per match: the original Quick Game match is always a single round
  (the original ROUNDS option does not apply to it), so it is not offered.
- Matches are 1 v 1 (Melee) or 2 v 2 (Team, Tag Team); the original engine runs at
  most four fighters. Teams therefore have exactly two members; 1 v 2, 3 v 3 and
  teams of one are not offered. A free-for-all is only used for Melee playoffs
  (2–4 fighters).
- Tag Team: two teams of two; each human controls his or her own character.
- The Boxing Ring and Hell are not used with CPUs (the original arena screen excludes them).
- Skins: only the skins unlocked in your save can be chosen.

## Saves

`_PROFILES/slotN/tournament.dat` (checked, atomic; `.previous` kept). The v0.90
format is converted once on load (its wins count as KO wins). The setup screens
keep their choices for the session; a setup that was not started is not saved
across a restart. Rolling back to v0.90 ignores a v0.91 tournament file.
