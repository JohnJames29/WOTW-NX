# Expert combat experiment: implementation and limits

Historical implementation record for the expert candidate. The user subsequently
reported substantially stronger AI and completed Tom before a later allocation
failure. Current stability work and acceptance limits are in STABILITY081_REPORT.md.

Foundation: the user-tested adaptive v0.81.0 candidate. Its native pairing was
accepted on hardware. Controller mappings, title prompts, pairing, profile UI,
original game data and public v0.80.0 are preserved. No Tournament expansion or
graphics optimization is included. This candidate still requires one physical
acceptance session; it is not a public replacement yet.

## Original mechanics and execution

The expert layer issues commands at the existing CPU seam after the original
navigation/target selection. Commands then execute the original 3E290 conversion,
38950 combat filter, 38190 state selector and 39780 animation transition.
It never writes a fighter's chosen action, health, speed, animation clock,
position, facing direction or hitbox to manufacture a successful tactic.

| Technique | Verified original mechanism |
|---|---|
| Existing B B X / B B Y techniques | Jump request 4, buffered second jump C -> D, then attack 8 or 10 -> aerial state 1C or 1D |
| Existing three-hit attack chains | Original states 0 -> 1 -> 2 and 3 -> 4 -> 5, using the character's actual combination windows |
| Guard and release | Original requests 400 / 800 / 1000; states 10 / 11 |
| Grab/pickup/catch | Original contextual request C0003; 38510 checks target state, distance and actual eligibility |
| Weapon throw | Original CPU request 100000, also used by 49B5E/49E2A/49EF1; unchanged ownership, flight and contact rules |
| Taunt / Rage activation | Original 10000 / 8000 requests, original gauge restrictions, states 3A / 28 |
| Weapon chains | Original release group E0 and continuation clock > 9; original weapon filter selects permitted variants |

These logical engine commands do not change any physical controller mapping.
The animation replay confirms real selected/committed states, rather than just
counting a requested button. Resources, navigation and full combat simulation
are explicitly outside that replay. Full matches for every character/weapon
combination have not been automated.

## Expert baseline and learning

An expert baseline is available immediately: valid ground/aerial combinations,
grabs against guard or taunt, varied offense, bounded defense, safe taunting,
Rage use, avoiding unfavorable Rage exchanges and contesting approached items.
The original AI still supplies navigation, targets and unsupported weapon choices.
Movement direction changes retain the original requested magnitude and require
the original local-space checks; positioning attempts have a time limit.

The previous trend sampler observed every sixth frame. The expert model now
observes every delayed frame and groups actual action-state transitions into
techniques. Twelve presented frames separate opponent observation from decision
use. Own animation timing is immediate, so this observation delay does not cause
the CPU to miss its own combination windows. There is no access to human input
packets, future moves, hidden RNG or forced perfect reactions.

Each human slot has bounded context/action utilities. Contexts distinguish
guard, aerial combat, recovery, weapons, Rage, taunts, movement and local object
opportunities. The model records situation, actual technique and outcome. A
return hook after original health subtraction records accepted HP loss using
verified strike, grab, thrown-fighter, owned-object and status attribution.
Rejected/invulnerable hits do not become imaginary damage. Unattributed arena
damage does not receive an invented attacker. CPU action requests must reach an
actual matching state before they receive successful-action credit.

Successful human examples increase comparable choices; punished examples lose
priority. CPU outcomes also adjust utility, including the bounded guard-versus-hop and
projectile-catch choices. Held guard only becomes a defensive learning episode
when an actual visible threat exists. A catch remains identifiable after the
weapon leaves its previous owner. Exponentially decaying estimates
allow strategy changes to replace earlier assumptions. CPU-versus-CPU results
do not train an unrelated human slot. Projectile prediction uses past observed
positions with finite timing, cooldowns and misses; it cannot guarantee a catch
or perfect block.

The existing WAI1 model remains unchanged on disk. A separate 3,864-byte WEX1
expert sidecar is checked, bounded and saved atomically per profile, with previous
version recovery. No original campaign attributes, unlocks or character stats
are stored in it. Save operations occur at existing profile/match/exit boundaries.

## Environmental combat scope

The original 34150 / 34260 routines establish fifty object slots, their stride,
positions, contact types, ownership and lifecycle fields. The expert examines
local, live type-3 contact objects and type-3/6 item opportunities. It scores
lanes containing multiple contact objects and can position before attempting a
legal grab or attack. The engine determines the actual throw, collision,
breakage and damage. It does not create scenery interactions.

This is **limited environmental planning**: static walls, arbitrary hazards,
all destructible types and guaranteed multi-object impacts are not mapped.
Incoming-object trajectory prediction is approximate. Effectiveness in real
arenas, navigation near furniture and prevention of item collection still need
physical observation. Those limitations are not treated as complete support.

## Why earlier tactic counts were zero

The old implementation had no advanced combo executor and could miss brief
attacks between samples. Bait depended on narrow learned lateral-evasion
conditions; alternative attacks were primarily guard grabs. Flanking required an
allied CPU, so zero is expected in ordinary one-CPU Challenge fights. Increasing
these counters alone would not prove better combat. This update reports actual
observed techniques, executed states, accepted hits, received hits, refused
requests and outcome-event drops separately.

## Challenge completion fault

The full supplied log ends at the original front-end screen dereference
0001D477, with EAX = 0, after Challenge completion. It records Quick Game and
Tournament selection earlier, then Challenge matches.

Original main-menu Tournament selection sets FE+508. Quick Game clears it, but
original Challenge entry at 214C3 and main-menu re-entry at 21010 omit the reset.
The post-match screen factory therefore can rebuild only Tournament screens
13/16/17. An ordinary main-menu transition then reads a missing screen pointer.
The original executable reproduces the null read at exactly 0001D477 under this
sequence. With the normal factory flag, all 22 screens are constructed and the
same main-menu transition enters successfully.

A signature-checked hook clears the flag at Challenge entry before the original
initialization continues. It does not suppress null reads, retry the launch,
skip results, rewrite progression or grant rewards. A diagnostic-only transition
observer records any remaining missing-screen request before the original access.
The actual failing hardware log does not record its pending screen index; the
reproduced defect strongly matches it, but does not exclude another physical
cause. Completing the full Tom sequence remains a required acceptance check.

## Validation and interpretation

Candidate-bound JSON reports accompany the release. They distinguish production
ARM64 execution, owned x86 replay, native simulation and actual hardware.

- Original selector/commit replay: 44 combo checks, six strict weapon windows and 79 actual state
  commits across eleven character classes; both three-hit chains and both aerial
  alternatives are legal. These are original rules, not invented state tables.
- Production M2 and M1 replay: integrated policy -> original filters -> original
  selector/commit reaches complete ground and double-jump aerial sequences.
- Original health calculation with return instrumentation preserves baseline-20
  damage as 20 on Extreme and 25 CPU / 15 human on Unfair, with balanced callbacks.
- Contextual policy fixture: primary choices change from 254/500 to 393/500 after
  successful examples, then back to 254/500 after punished examples. This proves
  policy selection changes; it is not a match win rate or human-skill assessment.
  A separate defense fixture changes guard choices from 418/500 to 440/500 after
  successful defensive examples, while retaining a bounded failure chance.
- Profile tests preserve a progression fixture, isolate expert models and recover
  a checked previous sidecar after truncation. Both sidecar formats are retained.
- ASan/UBSan, original feature gates, controller assignments/mappings, CPU and
  floating-point regressions, installation and package checks are reported with
  their actual results, not inferred from compilation.

Extreme and Unfair call the same policy/learning code. Extreme retains normal
combat statistics; only Unfair applies the existing CPU 125% / human 75% HP and
owned outgoing damage in applicable CPU matches. Easy/Medium/Hard remain original.

No new Switch FPS, expert balance, all-character completion, guaranteed perfect
defense or complete stability claim is made. Use the single combined acceptance
procedure and retain the supplied tested rollback.
