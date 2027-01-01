# Audio and shoulder-control stability correction

This candidate includes the preceding memory/Challenge stability changes and
preserves the accepted expert AI and native controller pairing. Only main.cpp,
the audio bridge/header and a new gameplay-shoulder helper change at runtime
relative to that source checkpoint. Face buttons, stick orientation, combat
combinations, saved progression, learned data and difficulty rules are unchanged.
This candidate has no physical Switch acceptance yet.

## Confirmed music defects

The old stream flush cleared packets and playback but retained `primed=true`.
Its next GetStatus returned `0x40000` (drained/end-of-track) even before a new
packet was submitted. The original music pump at `000891E0` interprets that as
track completion: it clears the playing flag at `01642954`, requests another
flush, and skips its packet producer. Reusing a stream between rounds or tracks
therefore could end playback before the next round's data was fed.

The old DirectSound device Release also flushed every child sound object,
regardless of their independent references. A temporary device interface release
could silence a still-live music stream or voice. Child objects must keep their
own playback lifetime; the game's stream Stop/Flush/Release still stop them.

The complete old/new production audio bridge probes reproduce both defects:

| Probe | Previous stability source | Corrected source |
|---|---|---|
| Status after completed stream flush | `0x40000` | `0` until genuinely primed again |
| Original music pump playing flag | Cleared | Retained |
| Original pump queries producer slots | 0 | 3 |
| Temporary device Release preserves live child | No | Yes |

Flush now resets priming, retires only matching-generation packet completions,
and removes retired completion records. Old callbacks cannot later overwrite
reused packet status slots. Device references no longer flush child objects.
Invalid supplied stream formats fail creation, and shutdown clears backend
latches for safe reinitialization. Music is never forcibly restarted per frame.
Original track selection, looping/playlist code, stop requests and timing remain
in the guest. This is a verified lifecycle defect and original-code replay,
not proof that every audible transition on hardware is resolved.

Bounded `[music-stream]` records describe creation, starts, refills, pause,
flush, drain and release, with token, generation, channel count and queue state.
Lifecycle records are capped at 512; final counters retain totals. Existing
RAM-deferred logging remains active. `[music-lifecycle]` reports match/front-end
boundaries, live objects and stereo queues. `healthResetSerial` is a fighter
health-reset serial, not an exact round count. Stereo identifies music candidates
without assuming every stereo stream is a soundtrack.

## Original gameplay shoulder channels

Owned executable inspection and execution establish White as the Tag channel,
RT as guard, and Black as the original Taunt/Rage input. The original human
command builder (`0003E610`), button translator (`000139F5`) and Tag eligibility
block (`00042ED2`) execute in tests. No host fighter swap or Rage bypass is added.

| Controller | Tag | Block | Taunt/Rage |
|---|---|---|---|
| Full / paired / attached Handheld | L | R | ZL + ZR |
| Single left sideways | Release Left SL alone | Left SR | Left SL + Left SR |
| Single right sideways | Release Right SL alone | Right SR | Right SL + Right SR |

Each side uses its own raw HID bits, preserving the existing face/stick rotation.
The inspected [Dolphin-NX source](https://github.com/NaGaa95/dolphin-nx/blob/master/Source/Core/InputCommon/ControllerInterface/Switch/Switch.cpp)
also groups SL with logical L and SR with logical R; its applet/assignment code
is not copied or substituted for the working WOTW pairing implementation.

Single-controller Tag commits on **solo release**. This deliberate release edge
lets even a long-held SL become a chord without already switching teammates.
SR Block is immediate. A chord owns both shoulders until both are released;
partial releases cannot produce Tag or Block. Tag remains stable across repeated
GetState calls within the same frame, then clears. Four independent histories
reset on source/epoch changes and use the existing post-pairing neutral gate.
The chord forwards the original Black hold, not repeated synthetic presses;
original animation, gauge and action filters remain authoritative.

This replaces the previous stick-click shoulder modifier. It does not alter
player face controls, UI prompts, pairing, movement or CPU adaptive decisions.

## Internal validation

- Native audio: 24 modeled matches / 120 flush-rearm cycles, pause/sync,
  host-menu pause, temporary device releases, stale completion-slot checks,
  300 stream recreations, clean shutdown/reinitialize and 12,000 continuous
  output blocks (256 simulated seconds). One host stream record and four output
  buffers stay bounded. Synthetic PCM uses the same representative 4,160-frame
  packets as the owned-XADPCM replay. Actual guest packet sizes vary by track;
  this fixture is not a measured hardware cadence or complete original song loop.
- Compiled production ARM64 audio: 12 re-arm cycles using owned stereo XADPCM,
  51 submissions / 156 output buffers, 144 nonzero buffers, pause/sync, device
  ownership and shutdown. Packet producer and Horizon services are boundaries.
- Native shoulder state machine: 423,568 checks, both sides, full-controller
  truth table, long asymmetric holds, repeated chords, partial releases,
  reassignment and four independent histories.
- Compiled production input: 1,098 directed checks in both layouts. Forty-two
  resulting packets execute through the original Xbox button/command code;
  White generates Tag only through its original eligibility/edge gate, guard
  has original press/hold/release commands and Black retains Taunt/Rage.
- Retained exhaustive compiled input, title/profile, original combat, adaptive
  policy, native pairing wrapper and save regression suites are repeated.
  Exact source checks preserve the entire pairing/polling region and all
  main.cpp code outside reviewed shoulder, audio diagnostic and banner edits.
- New audio/shoulder harnesses run natively and under ASan/UBSan; memory/VM,
  profile endurance and retained feature sanitizer suites run separately.
  Scoped Clang analysis includes the new production modules through their
  harnesses; it is not whole-program analysis.

The supplied `validation/` JSON is bound to the candidate ELF or runtime-source
hashes and records the final result of each gate. CPU/JIT, code-cache/deferred
logging, memory/heap/resource replay, actual Windows installer, ISO/XISO,
independent source rebuild and final archive checks remain required package gates.

## Preserved memory fixes and remaining limits

The game still has its original 64 MiB contiguous pool. Port scratch is isolated
inside unchanged guest backing; VM decommit keeps reservations; unfinished save
transactions are not committed. The previous `1D477` Challenge guard is retained.
See `STABILITY081_REPORT.md` for the verified allocation defect and the limits
of the supplied physical memory evidence. No real saves are used by tests.

No full original multi-round match, complete Tom/Jerry Challenge endurance,
audible output, controller radio, applet visual, suspend/resume or new Switch
performance result is claimed from these fixtures. Use the one consolidated
`AUDIOINPUT081_HARDWARE_TEST.md` session before promoting this experiment.
