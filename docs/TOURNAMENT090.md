# Tournaments (v0.90.0)

Main menu → **TOURNAMENT** opens the v0.90 tournament screen:

| Choice | What it is |
|---|---|
| ELIMINATION | Knockout bracket of 4 or 8 fighters. Lose once and you are out. |
| POINTS LEAGUE | Round robin of 3–6 fighters. Win 3 points, draw 1, loss 0. |
| ORIGINAL TOURNAMENT | The game's own first-to tournament with its original setup screens. |
| RESUME SAVED … | Appears when the active profile has a tournament in progress. |

Every match is a normal original Quick Game match: the original characters,
arenas, rules, HUD, music, AI and all five CPU levels (Easy, Medium, Hard,
Extreme, Unfair) are used unchanged. The tournament layer only chooses who
fights where and records the results.

## Setup

- **FIGHTERS** – Elimination 4 or 8; Points League 3, 4, 5 or 6. Empty places
  are filled by CPU fighters drawn from your unlocked characters.
- **PLAYERS** – 1 to 4 local humans. Humans are seeded apart in a bracket, so
  two humans never meet in the first round when that can be avoided.
- **CPU LEVEL** – applies to every CPU fighter in the tournament.
- **ARENA** – RANDOM, ROTATE (cycles through the unlocked arenas in order) or
  one fixed arena.
- **CPU VS CPU MATCHES** – WATCH (played out on screen as a normal CPU match) or
  SIMULATE (decided instantly by an even, repeatable draw from the tournament
  seed; all CPU fighters share one CPU level).
- **CHOOSE CHARACTERS** – one pick per human player, then START TOURNAMENT.

After START the controller screen opens so each player can confirm a controller
(native pairing, single sideways Joy-Cons and the shoulder mappings work as in
Quick Game).

## Hub

The hub shows the bracket or the league table and the next match.

- **FIGHT!** – starts the next match that involves a human.
- **WATCH CPU MATCH / SIMULATE CPU MATCH** – the next match has no human.
- **SIMULATE ALL CPU MATCHES** – resolves every CPU-only match up to the next
  human match.
- **CONTROLLERS** – reopens controller assignment.
- **SAVE AND EXIT** – stores the tournament and returns to the main menu.
- **ABANDON TOURNAMENT** – asks for confirmation, then deletes it.

When a match ends, the result screen's countdown returns straight to the hub
(FIGHT AGAIN is not offered inside a tournament). A drawn Elimination match is
replayed; a drawn league match gives both fighters one point. League ties are
broken by points, then wins, then the head-to-head result.

If a match is quit from the pause menu before a result, nothing is recorded and
the hub offers the same match again.

## Saving

Each profile keeps one tournament in `_PROFILES/slotN/tournament.dat`
(checked, versioned; a damaged file is ignored, never half-loaded). It also keeps
the profile's Elimination and League title counts, shown on the tournament
screen. Original game saves and Quick Game/Challenge progress are not changed by
tournaments. Starting a new tournament while one is saved asks first.
