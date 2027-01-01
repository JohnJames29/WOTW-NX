# WOTW-NX v0.80.0 — verification and release scope

This release rebuilds the verified r28 homebrew implementation with official
version and output names. The release gates require every check below to pass
against the exact packaged NRO, ELF, setup and complete source archive.

## Implementation preservation

- All 112 other runtime source files remain byte-identical to r28. The only
  change in `source/main.cpp` is the startup identification string.
- Gameplay configuration, compiler optimization flags, rendering quality,
  clocks, geometry/JIT logic, timing, controls, audio and saves are unchanged.
- Legacy registered runtime profiles remain intact. The r28 binary, source ZIP,
  installer and ELF are protected with a checked SHA-256 manifest.
- Relinking after the new startup string changes addresses/build identifiers;
  this is a source rebuild, not an NACP patch on an older NRO.

## Build and metadata

- Clean 73-unit devkitA64 build; NACP display version is `0.80.0`.
- Original title, author and cover icon are preserved.
- Build outputs are `WOTW-NX-v0.80.0.nro` and `Setup-WOTW.exe`.
- Windows fixed file/product version is 0.80.0.0, with display strings `0.80.0`.
- The actual EXE embeds this new program with the established control-layout
  mapping and launcher normalization. Its NACP also displays `0.80.0`.
- A second clean build from the exported public source regenerates private
  translated regions from the owner's executable and compares program bytes,
  allowing only GNU build-ID metadata differences.

## Regression and installation checks

- 24 production ARM64 regression suites and 23 targeted suites are rerun.
  The historical r27 reference is retained by tests whose expected improvements
  or corrected floating-point cases are defined against that version.
- 524,288 compiled input-hook states cover four slots and both layouts;
  eight simulated disconnect/reconnect cases pass. OS polling is stubbed.
- 35 prepared-folder tests cover current/legacy filenames and programs,
  reversible layouts, backups, saves/settings preservation and corrupt NROs.
- Full native Windows installer tests check all 453 required assets, audio,
  fresh installs, exact r28 upgrade, repeat install, Unicode/space/nested paths,
  corrupt/missing inputs, invalid payloads and staged-copy failure rollback.
- Four actual public EXE invocations cover verify-only, complete install, r28
  upgrade preserving user state, and prepared-folder layout change. Exported
  diagnostics contain no absolute personal source paths.
- Code-cache capacity is checked with profiling off/on; production deferred
  logging is exercised without gameplay file writes or flushes.
- Existing geometry differential evidence (9,385 mesh parts, 234,806 checks)
  is retained with its component hashes, backed by byte-identical renderer and
  geometry source. No new geometry implementation is introduced here.
- ZIP integrity, member checksums, source filtering, installer payload identity
  and exact r28 rollback archive are checked during packaging.

## Hardware evidence and remaining limits

The user reports smooth, playable r28 four-player matches on original Switch
hardware in Ice/Snow and Desert/Wild West. The v0.80.0 rebuild is validated by
these automated checks; it has not received a separate physical Switch test.
No new measured FPS, locked 60 FPS guarantee, complete-game compatibility,
exhaustive character/arena coverage or actual wireless-pairing test is claimed.
Windows installer GUI interaction is not automated; the actual EXE's quiet CLI
and shared native installation engine are tested. Historical engineering reports
retain their original dates/versions and are not new hardware measurements.

See `validation/`, `PACKAGE_CHECKS.json` and `SHA256SUMS.txt` for the exact build,
source and executable bindings. No original Xbox executable, game assets or
private game-derived translation source is included in the public packages.
