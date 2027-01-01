# v0.81.0 adaptive integration — evidence and limits

Historical report for the earlier adaptive candidate. Current implementation,results and remaining limits are in [EXPERT081_REPORT.md](EXPERT081_REPORT.md).Foundation: protected corrective-2 NRO/source; public v0.80 untouched. No Priority2
tournament expansion or renderer rewrite. Original engine, audio, asset decoding,
controls mapping and rendering implementation remain unchanged.

## Confirmed defects and integration

The earlier tactical layer counted held attack frames rather than learning
independent attack transitions. It mistook airborne states C/D/E/48 for guard
states; the original guard filter recognizes 10/11. It alternated primary attack
with pickup-bit1. The original controller builder requests contextual B as
C0003, X as10, Y as8, A/jump as4, and guard as400/800/1000. A deeper trace showed
4000 is produced by original right-stick rotation detection (3E4D0), and filtered
out while unarmed; it is not used as a fabricated dodge. Evasive hops use the
original jump request. Attack-release groups remain distinct from starts.

The supported executable's attack-class table at172D00 ends at action4B; +11
contains classes1..18. The first entries are attacks, not idle states. Unknown
states never index beyond the table. The original AI's selected-target
indirection and downstream eligibility remain authoritative.

## Online learning and fairness

An 8,172-byte fixed-size object holds four human-slot models and bounded frame
history. Observations are delayed12 presented frames; this is at least200ms at
60Hz, longer when frames miss. No controller packet, future state, queued attack,
RNG or speed modifier enters the model. At most one sample per human slot every
six frames updates a48-sample recent window and slower bounded trends.

Observable approach/retreat, guard, lateral evasive movement under pressure,
airborne movement, close/far spacing, actual attack starts, context/combination
repetition and visible post-attack misses influence tactics. Recent behavior has
higher weight; a changed strategy replaces old assumptions. Guard pressure
selects contextual grabs where the original game permits them. Repetitive
pressure selects varied guards/hops and spacing; retreats select bounded
interception from past displacement; frequent evasive movement changes commitment
timing. Allied spacing preserves original movement magnitude and only adjusts
an existing nonzero navigation vector in an unobstructed local fixture.

Both advanced levels execute the same policy. Easy/Medium/Hard bypass it. Extreme
has normal HP/damage/speeds. Unfair's established once-per-round125/75 HP and
owned outgoing damage boundaries remain; PvP and unowned arena damage remain
original. These are game command requests, not forced animation/state changes.
The original conversion3E290 and combat filter38950 can reject them.

Per-profile ai_model.dat is2,948 bytes, explicit endian layout with version,
bounds and checksum. Slow trends persist; recent frame/policy state resets each
round. Atomic writes happen between matches/profiles or on clean exit. Load
checks exact size/EOF/checksum and recovers a previous valid generation or starts
fresh. Original save formats/statistics are unchanged. Diagnostics are compact,
RAM-deferred, periodically report tendencies and aggregate selected responses.

## Pairing route and controller modes

Previous ForSystem(true) requested qlaunch-style UI; the user's hardware report
establishes it opened the wrong landing screen. The candidate calls documented
hidLaShowControllerSupportForSystem(...,false). The actual linked libnx packet
uses Controller applet0C, AllForeground0, HOS23 API version8, private flag0=0,
flag1=1 and support mode0. The regular application API's optional skip behavior
is avoided. There is no fallback to generic settings or an invented applet API.

Actual source: [libnx header](https://github.com/switchbrew/libnx/blob/master/nx/include/switch/applets/hid_la.h),
[implementation](https://github.com/switchbrew/libnx/blob/master/nx/source/applets/hid_la.c).
[Dolphin-NX HID reference](https://github.com/NaGaa95/dolphin-nx/blob/master/Source/Core/InputCommon/ControllerInterface/Switch/Switch.cpp)
confirms the need to include Handheld for the first controller, but does not
supply the pairing mechanism.

Operation mode AND actual connected Handheld style determine attachment.
Portable wireless is tabletop. Attached P1 is a separate physical source from
wireless No1; no OR-merged fighter packet or duplicate source is allowed. At
most four slots are exposed. The single-player SDK option admits attached
Handheld but overrides count limits, so it is used only for attached unknown/
one-human setup. Confirmed multiplayer uses multi mode for remaining wireless
slots with min0 while the game retains attached P1. No controller is forcibly
detached. Changes refresh enumeration/epochs and neutral gates; cancellation
keeps prior menu/capacity. Native applet visual behavior, firmware privileges and
mixed attached/wireless return behavior cannot be established by SDK packets.

## Completed validation and remaining acceptance

See validation/*.json for the exact candidate hashes and final counts. New tests
cover eight simulated tendencies, strategy reversal, identical advanced policy,
bounded memory/sidecar corruption, isolated persisted profiles and controller
source combinations. Actual production M2/M1 hooks feed original command
conversion and filtering:14,400 fixture frames, six styles, identical results.
Repeated-attack fixtures produce guards/hops; guarding fixtures produce legal
grabs; original inhibition flags still reject requests. These skip intervening
world movement and model loose-weapon scanning, so they are NOT complete fights.

Retained regression gates exercise original difficulty/menu paths, title/profile
flow, numerical HP/damage, audio continuity, startup/JIT lifecycle, controls,
installer/migration and the numerical/JIT suites. Sanitizers cover production
feature code plus bounded model stress. Complete original game simulation,
expert challenge, physical controller/radio/applet/keyboard behavior, sleep/resume
and stability across every character/arena remain unverified until hardware.
Do not infer wins, 60FPS or exact UI from passing automated tests.
