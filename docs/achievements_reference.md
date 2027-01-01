# Achievement set reference (v0.94, all 55 detected)

Source: RetroAchievements "Tom and Jerry in War of the Whiskers" base set
(https://retroachievements.org/game/21156, PlayStation 2 set by Candyiela; read
2026-10-30): 55 achievements, 391 points. The RetroAchievements conditions are PS2
memory addresses; the port re-derives every condition on the Xbox game's own state.
Badge images are not copied (icons come from the user's installed game files).

"Hard" means HARD, EXTREME or UNFAIR (match difficulty ≥ 2). "Power n" is the Quick Game
SET POWER bolts: n bolts = front-end value n−1 (team record +0x4A8, 0..5; 0x40C2C moves
the fighter's stats (100−base)·value/6 towards 100). "Fight time" starts when the
round's READY/FIGHT introduction ends (master+0x1C90C). Versus = Quick Game (not a
tournament). All 55 are detected (v0.94 final: the 15 stage achievements were added from
the original's hidden weapons, statuses and stage hazards, below).

**Hidden ("special") weapons.** Every arena except Raging Mouse and Some Like It Hotter has
one: its descriptor (the arena's static item table, 0x80 bytes per kind, kind at +0x7D) has
+0x6A set, and the item spawner (0x316C1) only spawns it once the arena's destructibles
manager (objmgr+0x145C, destroyed count +0x476) has reached MAP DESTROYED (0x3701C sets
objmgr+0x1D8A/0x1D8B). Kinds: A Fridge Too Far 7 (rotten egg carton), Haunted Mouse 5
(pirate sword), Scrap Yard 8 (hammer), That Sinking Feline 5 (octopus), Snow Fight 0 (frozen
barrel), Luncheons and Dragons 11 (sword), Paws 12 (electric eel), Towering Infurno 6
(dynamite), Frankenmouse 9 (electric bomb), Unfurgiven 8 (branding iron), Ciao Meow 0
(beehive). Every hit is read at the original damage routine (0x45BE0) with its call site,
the item's kind, the effect the original selected from table 0x173A88 (arena × kind × hit
column) and, for strikes, the column; the blow that leaves the opponent at 0 health is the
knockout blow. Effect 17 (rotten eggs, frozen barrel) requests status bit 21, which the
original's request handler (0x3B580) turns into the poison (A Fridge Too Far: status 2 for
10 s, health drained at 0x41B75) or the freeze (Snow Fight: flag 0x4000, drained at
0x43C9C); the status is credited to the hit that requested it.

**From an existing save** (progress made before achievements existed) only what the
game saves can be proven. Its save (`save.xsv`, signed) holds one 0x74-byte block
(0x16A1F8, written at 0x145D9): the costume list of the 11 characters, the unlocked
characters and arenas, seven flags (the ALL COSTUMES cheat, the red theme, ...) and the
settings (volumes, time limit, rounds, difficulty). So #1–#9 and #12 (Challenge reward
characters) and #13–#18 (complete costume sets) are recognised; every other achievement
needs an event (a time, a round, a hit, a tag switch, a PURRFECT) that the game never
records, and is earned by playing.

Spellings on that page agree with the Xbox arena title art: "Towering Infurno",
"Unfurgiven" (the fandom wiki writes "Towering Inferno", "Unfurgivin").

| # | Title | Pts | Condition | v0.94 detection |
|---|---|---|---|---|
| 1 | The Cat Concerto | 5 | Beat Challenge Mode as Tom. | Original Challenge final-stage code (0x2DEAB) for the character; from a save: the character's reward character is unlocked. |
| 2 | Mouse Trouble | 5 | Beat Challenge Mode as Jerry. | Original Challenge final-stage code (0x2DEAB) for the character; from a save: the character's reward character is unlocked. |
| 3 | Quiet Please! | 5 | Beat Challenge Mode as Spike. | Original Challenge final-stage code (0x2DEAB) for the character; from a save: the character's reward character is unlocked. |
| 4 | Casanova Cat | 5 | Beat Challenge Mode as Butch. | Original Challenge final-stage code (0x2DEAB) for the character; from a save: the character's reward character is unlocked. |
| 5 | The Milky Waif | 5 | Beat Challenge Mode as Nibbles. | Original Challenge final-stage code (0x2DEAB) for the character; from a save: the character's reward character is unlocked. |
| 6 | Little Quacker | 5 | Beat Challenge Mode as Duckling. | Original Challenge final-stage code (0x2DEAB) for the character; from a save: the character's reward character is unlocked. |
| 7 | That's My Pup! | 5 | Beat Challenge Mode as Tyke. | Original Challenge final-stage code (0x2DEAB) for the character; from a save: the character's reward character is unlocked. |
| 8 | Flirty Birdy | 5 | Beat Challenge Mode as Eagle. | Original Challenge final-stage code (0x2DEAB) for the character; from a save: the character's reward character is unlocked. |
| 9 | The Mane Event | 5 | Beat Challenge Mode as Lion. | Original Challenge final-stage code (0x2DEAB) for the character; from a save: the character's reward character is unlocked. |
| 10 | I Fear No Man, but That Thing... Neither | 10 | Defeat Monster Jerry in Challenge Mode on Hard before he devolves (Versus allowed: Hard, player power 3, CPU power 6, victory under 20 s). | Challenge: Monster Jerry stage (front end +0x503 = 2) won on Hard+ while the devolve flag 0x15C47C4 is still clear. Versus: you power 3 (value 2) vs CPU Monster Jerry power 6 (value 5), Hard+, round won within 20 s of fight time. |
| 11 | Give It a Spin | 10 | Defeat Robot Cat in Challenge Mode on Hard staying far enough away to avoid his rotary attack (Versus allowed: Hard, player power 3, CPU power 6). | Robot Cat opponent (single), Hard+, round won without taking damage while Robot Cat is in action 62 (his propeller spin, identified from harness captures). Challenge, or Versus with power 3 vs CPU power 6. |
| 12 | King of the Whiskers! | 25 | Beat Challenge Mode with every character. | Unlocked with the last of #1–#9 (live or from the save). |
| 13 | Muscle Beach Tom | 2 | Unlock all the costumes for Tom. | Every costume of the character in the saved costume list (0x16A1F8: 5 ids + count, ids added once by 0x2DFA0; from a save or live). Page shows n OF m while locked; with the ALL COSTUMES cheat flag (0x16A253) shown as UNLOCKED (CHEAT). |
| 14 | Cruise Mouse | 2 | Unlock all the costumes for Jerry. | Every costume of the character in the saved costume list (0x16A1F8: 5 ids + count, ids added once by 0x2DFA0; from a save or live). Page shows n OF m while locked; with the ALL COSTUMES cheat flag (0x16A253) shown as UNLOCKED (CHEAT). |
| 15 | Hellish Pooch | 2 | Unlock all the costumes for Spike. | Every costume of the character in the saved costume list (0x16A1F8: 5 ids + count, ids added once by 0x2DFA0; from a save or live). Page shows n OF m while locked; with the ALL COSTUMES cheat flag (0x16A253) shown as UNLOCKED (CHEAT). |
| 16 | Trap Happy | 2 | Unlock all the costumes for Butch. | Every costume of the character in the saved costume list (0x16A1F8: 5 ids + count, ids added once by 0x2DFA0; from a save or live). Page shows n OF m while locked; with the ALL COSTUMES cheat flag (0x16A253) shown as UNLOCKED (CHEAT). |
| 17 | The Two Mouseketeers | 2 | Unlock all the costumes for Nibbles. | Every costume of the character in the saved costume list (0x16A1F8: 5 ids + count, ids added once by 0x2DFA0; from a save or live). Page shows n OF m while locked; with the ALL COSTUMES cheat flag (0x16A253) shown as UNLOCKED (CHEAT). |
| 18 | Snowbody Loves Me | 2 | Unlock all the costumes for Duckling. | Every costume of the character in the saved costume list (0x16A1F8: 5 ids + count, ids added once by 0x2DFA0; from a save or live). Page shows n OF m while locked; with the ALL COSTUMES cheat flag (0x16A253) shown as UNLOCKED (CHEAT). |
| 19 | Yolk's on You | 5 | Challenge/Versus: poison an opponent until knock out in "A Fridge Too Far" with its special weapon. | Knocked out by the poison drain (0x41B75) of a poison started by the human's rotten egg carton (kind 7, effect 17 → status 2 from the request handler 0x3BA95 on the next step). |
| 20 | Stabotage Completed - Ghost Is Clear | 10 | Challenge/Versus: defeat an opponent in "Haunted Mouse" through a 3-hit combo with its special weapon. | Knockout blow: the human's pirate sword (kind 5) strike that is the 3rd consecutive pirate-sword strike on that opponent (each ≤3 s after the previous, nothing else landed by the human, no hit back). The pirate sword's row in 0x173A88 knocks back on every column, so the original's uninterrupted 36/37/38 chain is rare with it; consecutive hits count. |
| 21 | Accidents Wheel Happen | 3 | Challenge/Versus: defeat an opponent in "Scrap Yard Scrape Up" with its special weapon. | Knockout blow: the human's hammer (kind 8), held strike or thrown. |
| 22 | Sorry for the Inkonvenience | 5 | Challenge/Versus: defeat an opponent in "That Sinking Feline" with its special weapon. | Knockout blow: the human's octopus (kind 5) hitting the opponent (thrown contact; it then sticks on the head). |
| 23 | Frost Come, Frost Served | 5 | Challenge/Versus: freeze an opponent until knock out in "Snow Fight" with its special weapon. | Knocked out by the freeze drain (0x43C9C, flag 0x4000) of a freeze the human's frozen barrel (kind 0, effect 17) started; a blow from anything else while frozen does not count. |
| 24 | Mark My Swords! | 3 | Challenge/Versus: defeat an opponent in "Luncheons and Dragons" through a 3-hit combo with its special weapon. | As #20 with the sword (kind 11): 3rd consecutive sword strike (the original chain: actions 36/37/38, columns 0/1/2). |
| 25 | Eelectric Shock! | 3 | Challenge/Versus: defeat an opponent in "Paws" with its special weapon. | Knockout blow: the human's electric eel (kind 12, effect 9 = electrocute). |
| 26 | You Really Blew This One | 5 | Challenge/Versus: defeat an opponent in "Towering Infurno" by hitting them perfectly with its special weapon. | Knockout blow: the human's dynamite (kind 6) hitting the opponent itself (contact 0x3F688, effect 13), not the opponent caught in the radius of an explosion (0x39110). |
| 27 | That Hertz! | 5 | Challenge/Versus: defeat an opponent in "Frankenmouse" with its special weapon or any of the stage's hazards. | Knockout blow: the human's electric bomb (kind 9, effect 9), or Frankenmouse's electricity (Frankenmouse class 0x66B30 → 0x401A0, request bit 11). |
| 28 | This Match Only Sparks 10 Seconds of Flame | 3 | Challenge/Versus: defeat an opponent in "Unfurgiven" with its special weapon. | Knockout blow: the human's branding iron (kind 8, effect 5 = set on fire). |
| 29 | Honey, Beehave! | 10 | Challenge/Versus: call the bees in "Ciao Meow" with its special weapon and let them defeat your opponent. | Knockout blow: a sting of the stage's bees (Ciao class 0x692A0 → 0x3FDB0, 15) after the bees were called by a beehive coming off a fighter (0x44510 → 0x689B0, hooked) that the human had stuck on it (kind 0, effect 8). |
| 30 | G.O.O.D. Boys | 5 | Tag Versus: win a round as Tom & Butch against Jerry & Nibbles in "A Fridge Too Far" leaving the map intact (Hard, unlimited time, max power). | Tag Versus, A Fridge Too Far, Tom & Butch vs Jerry & Nibbles, Hard+, unlimited, all power 6; round won with no map part destroyed this round (objmgr+0x145C+0x476 stays 0; reset each round at 0x36CC0). |
| 31 | Dynamic Beat Up | 10 | Versus: win a round as Lion against Monster Jerry in "Haunted Mouse" without repeating any attack (Hard, unlimited, max power). | Versus, Haunted Mouse (arena 1), you Lion vs Monster Jerry, Hard+, unlimited, every fighter power 6; won with no attack action used twice (attack class 1–18 of table 0x172D00, a restart of the same attack counts). |
| 32 | I've Got a Big Crush on You | 5 | Challenge/Versus: get the opponent inside the "Crusha" four times in "Scrap Yard Scrape Up" in one round on Hard. | Challenge or Versus, Hard+: an opponent of a human entering the Crusha 4 times in one round (Scrap class: level master+0x1C8F0 +0xC0A+i set while fighter i is inside, 0x69ACA; crushed at 0x69DE3). |
| 33 | Cruisin' for a Bruisin' | 25 | Versus: win a round as Tom against Jerry in "That Sinking Feline" grabbing and attacking only with items the CPU throws at you (Hard, unlimited, max power). | Versus, That Sinking Feline, you Tom vs Jerry (CPU), Hard+, unlimited, all power 6: every object you grabbed (+0x556F) had been thrown by the CPU (object class +0x1408 = 6 with its thrower at +0x1409) and every hit you landed was made with such an object (held strike or thrown back); at least one. |
| 34 | Snowball Fight Gone Wrong | 5 | Versus: win a round as Jerry against Duckling in "Snow Fight" only by throwing items (Hard, unlimited, max power). | Versus, Snow Fight (4), you Jerry vs Duckling, Hard+, unlimited, all power 6; every hit you landed was a thrown item (object contact / projectile call sites with you as the item's owner) and at least one. |
| 35 | Touche, Pussy Cat | 5 | Versus: win a round as Tom against Nibbles in "Luncheons and Dragons" attacking only with melee weapons (Hard, unlimited, max power). | Versus, Luncheons and Dragons (5), you Tom vs Nibbles, Hard+, unlimited, all power 6; every hit you landed was a strike while holding an item (the original's own item lookup 0x3A973), at least one. |
| 36 | Black Cat Bossa Nova | 10 | Versus: win a round as Butch against Tom in "Paws" without the Berserk bar reaching 100 % (Hard, unlimited, Butch min power, Tom max power). | Versus, Paws (6), you Butch power 1 (value 0) vs Tom power 6, Hard+, unlimited; your berserk bar (fighter +0x5590, capped at 100) never reached 100 and berserk never started. |
| 37 | Solid | 3 | Challenge/Versus: get the opponent stuck in the cement in "Towering Infurno" on Hard. | Challenge or Versus, Hard+: an opponent of a human hit by the cement (Towering Infurno's cement bags, kind 9, effect 16 = the original's immobilise request, bit 20). |
| 38 | Me, Myself, and I | 10 | Tag Versus: win a round as Tom & Robot Cat against Jerry & Monster Jerry in "Frankenmouse" without using the same character for more than 10 s in a row (Hard, unlimited, max power). | Tag Versus (front end +0x507), Frankenmouse (8), you Tom & Robot Cat vs Jerry & Monster Jerry, Hard+, unlimited, all power 6; at least one switch and no fighter on stage (+0x7023) longer than 10 s of fight time in a row. |
| 39 | Nowhere to Hide | 5 | Tag Versus: win a round without letting the CPU switch characters in "Unfurgiven". | Tag Versus, Unfurgiven (9), against a CPU team; the CPU team's fighter on stage never changed during the round. |
| 40 | The Tortoise and the Hare: Reimagined | 5 | Tag Versus: win a round as Eagle & Butch against Nibbles & Duckling in "Ciao Meow" only attacking while in Berserk mode (Hard, unlimited, max power). | Tag Versus, Ciao Meow (11), you Eagle & Butch vs Nibbles & Duckling, Hard+, unlimited, all power 6; every hit your team landed was dealt in berserk, at least one. |
| 41 | Blue Cat Blues | 10 | Beat Challenge Mode as Tom in 3:30 or less (Hard, unlimited time). | As the Challenge win, timed from the main-menu Challenge choice (match time only); every match Hard+ (HARD/EXTREME/UNFAIR) and unlimited time. |
| 42 | Dr. Jekyll and Mr. Mouse | 10 | Beat Challenge Mode as Jerry in 3:55 or less (Hard, unlimited time). | As the Challenge win, timed from the main-menu Challenge choice (match time only); every match Hard+ (HARD/EXTREME/UNFAIR) and unlimited time. |
| 43 | No Bones About It | 10 | Beat Challenge Mode as Spike in 3:15 or less (Hard, unlimited time). | As the Challenge win, timed from the main-menu Challenge choice (match time only); every match Hard+ (HARD/EXTREME/UNFAIR) and unlimited time. |
| 44 | Quick and Pleasant Butcher | 10 | Beat Challenge Mode as Butch in 3:25 or less (Hard, unlimited time). | As the Challenge win, timed from the main-menu Challenge choice (match time only); every match Hard+ (HARD/EXTREME/UNFAIR) and unlimited time. |
| 45 | No Nappies Zone | 10 | Beat Challenge Mode as Nibbles in 4:30 or less (Hard, unlimited time). | As the Challenge win, timed from the main-menu Challenge choice (match time only); every match Hard+ (HARD/EXTREME/UNFAIR) and unlimited time. |
| 46 | Without Feather Ado... | 10 | Beat Challenge Mode as Duckling in 4:10 or less (Hard, unlimited time). | As the Challenge win, timed from the main-menu Challenge choice (match time only); every match Hard+ (HARD/EXTREME/UNFAIR) and unlimited time. |
| 47 | Hounded on a Silver Platter | 10 | Beat Challenge Mode as Tyke in 4:15 or less (Hard, unlimited time). | As the Challenge win, timed from the main-menu Challenge choice (match time only); every match Hard+ (HARD/EXTREME/UNFAIR) and unlimited time. |
| 48 | Every Chick in the Book | 10 | Beat Challenge Mode as Eagle in 2:35 or less (Hard, unlimited time). | As the Challenge win, timed from the main-menu Challenge choice (match time only); every match Hard+ (HARD/EXTREME/UNFAIR) and unlimited time. |
| 49 | Race Colored Lion | 10 | Beat Challenge Mode as Lion in 3:40 or less (Hard, unlimited time). | As the Challenge win, timed from the main-menu Challenge choice (match time only); every match Hard+ (HARD/EXTREME/UNFAIR) and unlimited time. |
| 50 | The Time Is Meow | 25 | Tag Versus: defeat Jerry & Monster Jerry in "Haunted Mouse" in 2:00 or less using only Robot Cat (Hard, unlimited, max power). | Tag Versus, Haunted Mouse (1), vs Jerry & Monster Jerry, Hard+, unlimited, all power 6; only your Robot Cat ever on stage, round won within 2:00 of fight time. |
| 51 | Poor Fragile Thingies... | 10 | Tag Versus: defeat Tom & Butch in "Frankenmouse" in 0:30 or less using only Monster Jerry (Hard, unlimited, max power). | Tag Versus, Frankenmouse (8), vs Tom & Butch, Hard+, unlimited, all power 6; only your Monster Jerry ever on stage, won within 0:30. |
| 52 | Purrfect! | 2 | Challenge/Versus: win a round with a Purrfect score. | Original PURRFECT site (H_TourPerfect) with a human on the winning team. |
| 53 | Can't Get Any More Purrfect Than This! | 5 | Challenge/Versus: win a round with a Purrfect score without healing (Hard, CPU max power, CPU not Robot Cat). | PURRFECT (as #52) in Challenge or Versus, Hard+, every CPU opponent power 6 and not Robot Cat, and your health never below its maximum this round (so nothing was healed). |
| 54 | Flasktastrophe | 2 | Challenge: throw the Kjeldahl Flask at Monster Jerry to devolve him within the first 5 s. | Challenge Monster Jerry stage: the original flask devolve (0x3F437) with the flask thrown by you within 5 s of fight time. |
| 55 | Compulsive Unlocking Disorder | 10 | Unlock four costumes during the same round. | Four costume unlocks between two health resets of one round. |
