Historical corrective-2 report: later hardware feedback contradicted its pairing-screen and AI adequacy expectations. See FEATURE081_REPORT.md for this candidate.

# v0.81.0 corrective-2 experimental integration

One integrated correction of the existing experimental source. Public v0.80.0,
the preceding corrective source ZIP, ELF and NRO are preserved. This is not a new
performance campaign, tournament expansion or graphics backend. Existing saves,
profiles, assets, controls and configuration formats are retained.

## Evidence and confirmed defects

All four supplied screenshots and both complete logs were inspected. Their
identities and scope are recorded in validation/HARDWARE_EVIDENCE.json.

The 1,137-line first log is the successful M2 run with the frozen difficulty
selector. It reaches 6,330 swaps, clean PASS=1, and reports no dropped RAM-log
bytes. Its final combat/AI counters are zero; menu timing is not gameplay FPS.
The 214-line second log is the failed restart: jitCreate returns 0xD401, M1 is
selected, logger attachment and every CRT initializer complete, game main starts,
audout starts, then the log stops after two DSSTDFX.BIN opens. It does not stop
at logger attachment. Both runs report FW23.0.0, identical loader capability
hints, a 1 MiB main stack, and the same early guest backing address. No exception
PC, backtrace or fault-address report is available.

**Frozen difficulty: confirmed native bridge ABI defect.** The optimized native
host-call bridge published ESP/ECX/EDX, while mid-function feature hooks consume
live EAX/EBX/EBP/ESI/EDI too. The preceding ELF was reproduced freezing every
initial difficulty 0–4 in M2 while M1 advanced it. The earlier direct-hook tests
populated CpuState themselves and missed this boundary.

Feature IDs 80–111 now publish/reload all eight guest registers for static and
dynamic native transfers. Existing D3D/audio shims retain their lean ABI. Tests
execute production Run, emitted M2 or threaded M1, the original Fight Settings
input handlers, and the real feature callbacks. They cover every initial level,
both directions, confirmation, reopening and distinct profile preferences.
Checked preferences are authoritative for all five levels; legacy original saves
are consulted when there is no valid preference. Original tables/fields remain
bounded to 0–2, with separate host preview and distinct text IDs. Red Extreme and
Unfair values retain the original font and fade alpha. A failed preference write
keeps the selected session value and logs a warning rather than failing the guest.

**JIT lifecycle: confirmed missing cleanup, physical causality unproven.** The
preceding successful exit never called jitClose. CodeMemory handles and mapping
aliases must be closed before a resident loader reuses the application's heap.
Normal shutdown now disables native execution, invalidates entries, closes the
allocation exactly once, clears its pointers and reports the result before
freeing guest backing. Failed creation clears partial state. A close failure
prevents native reuse and causes a reported unsuccessful exit; it is not hidden
by retries or delays. M2 stays enabled and ordinary refusal still uses M1.

This leak is a plausible restart failure mechanism, especially with resident
loader reuse, but the supplied log alone does not prove the physical exception's
cause or that every FW23 CodeMemory refusal is a leak. Internal service models
cannot reproduce Horizon's permissions or a real exception. Bounded early-read
begin/end markers now identify the first 16 reads before the first swap; normal
gameplay logging remains RAM-deferred. The consolidated Switch evaluation is
required before declaring the reported crash fixed.

## Profiles and continuous music

The former nested selector paused audout and prevented the original guest music
producer from running. Simply unpausing/pumping it would eventually drain queued
streaming packets. Profiles now use a nonblocking per-swap input/render layer:
the original title and audio producer continue executing between UI frames.
Name entry uses the asynchronous native inline keyboard; accepting/canceling
names returns to the same profile lifecycle. The hidden keyboard is reused and
closed at application shutdown. Errors preserve existing profile data.

The installed BG1 background, FONT atlas and original executable glyph metrics
are retained. Text is slightly smaller. The selector draws into the configured
original scene framebuffer (640×360 at the default 50% scale), using the existing
linear-filtered scene presentation to 1280×720. It no longer renders sharply at
an unrelated full-resolution viewport. The original inactivity timer is kept
reset while profiles are open so the idle demo cannot replace the title behind
the selector. Physical inputs are suppressed from the original title until a
profile is selected and all controls are neutral. Switch title A and PlayStation
title Plus remain authoritative for both title states; ordinary PS menu confirm
remains B. Profile storage/atomic writes/migration stay in the existing system.

The production audio replay uses private original CottClub XADPCM packets,
actual AudioDispatch/AudioPump/decode/mix/completion code, and actual profile UI
frames including asynchronous rename. Its modeled producer/device boundaries
are explicit. PCM and packet status are compared against an identical stream
without profiles, over substantially longer than the initially queued audio.
This validates continuity of the integrated stream lifecycle, not audible Switch
output or an emulation of the complete original front end.

## Automatic native Change Grip/Order

The original front-end manager transition is signature-checked. Selecting Quick
Game or Tournament from the original main menu immediately calls
hidLaShowControllerSupportForSystem with the native system UI enabled. This is
the ControllerSupport/Change Grip/Order route, including already-connected pads;
it is not the generic Controller Settings applet. There is no custom pairing
page, bottom controller hint, shortcut requirement or confirmation before it.

The initial transition allows four slots. On confirmation of an existing
two-player tournament setup, the actual original player-status records select
two exposed playable slots; three/four-player setups expose four. Returning to
four-player flow restores four. Quick Game's existing human/CPU/off selection is
retained. The applet's success refreshes enumeration; cancellation keeps the
prior screen/capacity. Duplicate transitions are guarded, physical pads beyond
the playable cap are not forcibly disconnected, and returned inputs wait for
neutral. Original full/paired/sideways mapping remains intact.

Internal tests execute original main-menu and front-end manager code into the
production native bridge and SDK applet call. They inspect actual arguments and
test cancel, already-connected pads, two/four slots and no duplicate launches.
The radio service, visible Horizon UI and firmware permission behavior remain
hardware-dependent; installing an API call is not claimed as visual proof.

## Extreme and Unfair

The prior corrected attack-start/release signals, real target indirection,
bounded defense, counterattacks, spacing and original eligibility filters remain.
Another timing defect was found: 0x15C4710 is the game's inactivity timer, reset
by original player input at 0x2E000. Tactical observations now use the monotonic
presented-frame counter. Both advanced levels share exactly the same code and
12-frame delayed world observations; human input is never inspected. This is a
frame-based delay, not a promise of exactly 200 ms under missed frames.

Extreme keeps original HP/damage/speeds. Unfair uses CPU 125% / human 75% maximum
and initial HP and owned outgoing damage, applied once per fighter reset. Healing
and HUD follow actual maxima; human-only PvP, human-to-human hits, unowned
environment damage, movement, attack speed and saved attributes retain original
rules. Original health constructors, damage subtraction and input-command code
are exercised by retained tests. Tests verify numerical effects and delayed
behavior, not that the AI will defeat an expert or cover every combat path.

## Validation and limits

The release gate requires final-ELF-bound CPU, extension, feature, resource,
installer and source-rebuild reports. Exact counts/hashes are in packaged JSON.
Important new coverage includes the actual M2-to-feature seam, all five original
menu initial values, original mode transitions, profile/keyboard lifecycle,
streaming PCM continuity, repeated JIT allocation/run/close, explicit 0xD401 M1,
and original sound-bank loading with the private DSSTDFX input. Host profile,
menu and feature modules also run under ASan/UBSan. Numerical tests compare
against the retained reference; replay timing/instruction counts are not Switch
FPS. No Xbox assets, private trampolines or game-derived translation are exported.

Physical OLED/FW23 startup/restart acceptance, actual applet/keyboard presentation,
wireless reconnection, audible music, perceived AI difficulty and exhaustive
character/arena/Challenge stability remain unverified. There is no locked-60-FPS
or complete-game compatibility claim. Use the single combined hardware checklist
only after installing this one consolidated candidate.

Implementation references: [libnx 4.12 JIT lifecycle](https://github.com/switchbrew/libnx/blob/v4.12.0/nx/source/kernel/jit.c),
[resident homebrew loader](https://github.com/switchbrew/nx-hbloader/blob/master/source/main.c).
