# r23 baseline restoration — Switch verification pending

The r22 Switch test failed. This replacement restores the confirmed working
r16/r20 runtime and corrects the stale source used for the r22 rebuild. It makes
no new performance improvement claim. Switch verification is still required.

## Concrete regression found

The archived source was missing the first-swap call to `gGameplayLog.Defer()`.
That call is present in the **actual confirmed working NRO**. The r22 rebuild
therefore attached a RAM-capable log stream but never activated RAM buffering.
Its startup message described an available buffer, not its active state.

Until activation, the production log callback calls `fwrite` and `fflush` on the
SD file for every output chunk. The newlib stream is unbuffered, so formatted
diagnostics can produce numerous synchronous file operations. These writes are
outside the asset-read timers. Their stalls appear in untimed `otherMs` and can
trigger more hitch logging. The existing synthetic CPU/renderer tests used a
source-rebuilt baseline with the same missing call, so they missed the mismatch
with the actual playable NRO.

This is a confirmed behavioral regression in logging. Its exact contribution to
total Switch frame time has not been separately timed. It is not evidence that
all remaining game performance limitations are resolved.

## What the supplied Switch log actually establishes

* All 41 reported hitch frames have `ramLog=0`, despite a successfully attached
  2 MiB RAM log. The activation message and RAM-save footer are absent.
* Swaps 23–38 are a complete 16-frame span: median frame time **192.21 ms**, range
  **151.45–273.81 ms**, median `otherMs` **190.925 ms**. These are measured logged
  values for that span, not a claimed whole-run FPS average.
* The renderer census ends at 42 swaps with **zero pushbuffer/world draws**.
  The world-geometry cache was not processing this slow UI-only path. Setting
  `world_cache=0` would not isolate the demonstrated slowdown in this log.
* 5,737,691 of 5,737,903 guest instructions were JIT-executed (99.9963%). There
  were zero stale blocks, no M1 fallback entries and no repeated code-cache
  flushing. Interpreter fallback/cache thrashing is not supported as the cause.
* Steady-path texture/preparation/draw/present measurements are small. CPU/GPU/
  memory clocks are reported at 1785/460.8/1600 MHz at start and exit. A clock
  collapse or measured GPU saturation is not established by these data.
* There is no controlled working-version log for the identical workload in this
  attachment, no GPU timer measurement and no four-player ice match capture.
  `otherMs` is a remainder; it must not be labeled pure CPU execution time.

## What changed in the replacement

The runtime is restored from the preserved working source checkpoint, with the
missing first-swap RAM activation reconstructed from the real working binary.
All r22 world-cache, packed-vector JIT, diagnostic-counter, sequential buffering
and histogram changes are reverted. The extra cache/header code is absent.
The original JIT, asset-read behavior, renderer, audio, inputs, controller pairing,
simulation, clock policy, slice budget and timing behavior are restored.

The native Windows build helper now follows the original Makefile's object order.
The rebuilt **7,131,136-byte NRO program matches the actual confirmed working
program byte-for-byte except its two GNU build-ID descriptors**. No executable
instruction or other program data differs. This identity check is a release gate,
not a comparison with a source-only or synthetic baseline.

The launcher version is **0.73.0-rc1**. The engine deliberately still prints
`r16 performance 0.68.0`, because changing that string would change the otherwise
identical baseline program. The release contains one candidate NRO. The working
and failed builds, source ZIPs, configurations and supplied log are preserved
separately with hashes in `regression-work/preserved` in the development workspace.

## Validation completed before packaging

* Executed the first-swap activation instructions from the retained working NRO
  directly in an ARM64 CPU emulator. They activate buffering; the r22 path does not.
* Executed the real compiled first-swap hook and logger callback from r22 and r23.
  For 4,096 output chunks, r22 issues **4,096 file writes and 4,096 flushes**;
  r23 issues **zero gameplay file writes/flushes**. Ring overflow, byte order and
  clean-exit tail persistence pass. Stdio/GLES/audio boundaries are stubbed; these
  are file-call counts, not physical SD timings or Switch FPS.
* The r23 compiled ARM64 JIT self-test passes 91,168 cases with zero mismatches.
* All 524,288 button masks across four controller slots and both mappings pass
  in the complete compiled ARM64 input hook, including axes, packet numbers,
  disconnect handling and guest-stack cleanup. Hardware pairing is not emulated.
* Eleven Python/native Windows patch-core checks pass: style conversion, prepared
  XBE/font outputs, preserved legacy backups/settings/saves and corruption rejection.
* All 101 other runtime source files from the preserved checkpoint are unchanged.
  The only runtime source correction is the missing RAM-log activation block.
  Launcher/installer fingerprint metadata is updated for the rebuilt NRO.
* Package CRCs, file checksums, the retained runtime and the program-identity gate
  are checked. No original Xbox game assets or generated game-specific source is
  included in the public source ZIP.

These checks establish the restoration and prevent the prior source/binary
mismatch from recurring. They do not establish measured Switch performance,
full-game stability, audiovisual correctness or an extended hardware soak for
this newly packaged file. Follow `R23_HARDWARE_COMPARISON.md` for the next test.
