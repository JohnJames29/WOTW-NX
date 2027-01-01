# WOTW-NX v1.0.0 — release validation

These results were collected before the maintainer approved publication of
v1.0.0. No physical Nintendo Switch was accessed by the developer. Historical
machine-readable reports retain their original pre-publication status; the
approved release uses the same validated NRO and corrected installer paths.

## Installer correction after the approval build

Update mode now accepts compatible ISO/XISO images and original extracted Xbox
folders, as well as existing Switch installations. It previously disabled the
disc-image picker and required a root NRO. Those restrictions were removed;
executable, asset and conversion validation remains unchanged.

An original-source update deliberately omits configuration and all user data.
Merge it over the existing `switch/wotw_nx` folder without deleting that folder
first. Existing-installation updates still copy user files and create replacement
backups. A disc image cannot migrate saves from a differently named folder.

Production game source and the NRO are unchanged. The retained runtime results
below apply to that same binary. New browser/core/integration and ZIP-overlay
results are recorded in `validation/v100/disc-update/`; the earlier final audit
remains evidence for the unchanged runtime, not a hash of the revised installer.

## Latest requested adjustments

After the unchanged eight-second CRT/creator/legal sequence, the port now shows
an **unmodified static image of the first in-game loading screen**. It decodes
GFX/FE/LOAD_ENB.xmf resource LENB before the intro clock and uploads it once after
the sequence. There is no port-generated progress animation or new delay. The
same cover remains during blank startup frames; the one-shot handoff releases it
when the original game draws. It cannot restart during subsequent loading.
If the optional image cannot be decoded/uploaded, the last CRT frame is a logged
fallback rather than an invalid texture. No original loading or gameplay is skipped.

Achievements formerly used its own atlas footer path while Profiles/Settings used
the host-menu sheet. It now calls **AppendHostMenuHints**, the exact same footer
renderer as Profiles/Settings. Back icon/label coordinates, baseline, texture,
visible-size fit and label spacing therefore share one implementation. Achievements
data, unlocks and earning logic are unchanged; only its footer call changed.

## Evidence and completed checks

- Clean build: 80 translation units, devkitA64 GCC 16.1.0; frozen source inputs
  verified after compilation. NACP 1.0.0; JohnJames29 in active language records;
  original application title and icon preserved.
- Runtime: 50,342,821 bytes; SHA-256 `6d5d6185fdd3465648c01f80c08d7f89ccca967af97d57814e7bad861657ac79`.
- Static cover: production native loader decoded 512×512 RGBA pixels, byte-equal
  to the independent WebAssembly decoder output. Decoded SHA-256:
  2ce94a414b23230d1ceb401f6bc26b6d9cd5e488a0958972c0e4a309ca0d553e.
  These game pixels are private test data and are not distributed.
- Footer alignment: 60 exact comparisons of the Back icon and four label glyph
  quads, at 640/1280/1920 widths, against Profiles, Settings, Difficulty and Name
  Entry. Positions, UVs, color and texture match exactly. The production helper
  and native image-loader tests pass Address/UndefinedBehavior sanitizers.
- Production source contracts verify the one static upload, no animated bar,
  one-shot handoff and actual achievements-to-shared-footer connection.
- Production ARM64 ELF/JIT suite: 91,168 cases, zero mismatches in Unicorn;
  platform/cache/I/O stubs mean this is not a full console/gameplay test.
- Retained input tests cover real mode/pause flags and original Xbox analog
  serialization. Idle A remains equivalent to original +/Start only in the proven
  attract family 5/mode 7: 65,536 mode/family cases and four slots. Title/runtime
  hook uses PRESS + / A in lookup indices 46/156 and both string slots. Sixty
  localized legacy/current record cases, source contracts and handoff tests pass.
- 219 prompt pixel-raster checks, plus the shoulder and isolated profile suites, remain
  applicable. Original DDS prompt artwork and exact guide prompt_fit.py are
  preserved. Browser fresh/update/ISO/XISO and integrity checks are repeated on
  this runtime; 453 asset files match the actual legacy installer, and isolated
  saves/settings are retained. Final machine-readable results accompany source.

## Preservation and remaining limits

Installer revision 2 generates the final NRO from compiled ELF code locally in
Chrome, Firefox and WebKit. It never downloads a prebuilt NRO. All six tested
fresh/folder-update/ISO-update/XISO-update ZIPs contain a runtime byte-identical
to the approved NRO and 453 assets matching the native installer. Build-worker
failure handling, corrupted inputs and output digest rejection were tested.
The README was restored from the original public revision, changing only its
controls bullet and installation/updating sections. New evidence is recorded
under `validation/v100/browser-nro-build/` and docs/BROWSER_NRO_BUILD.md.

The 8-second frame pack, engine/JIT, native renderer, audio, AI, controller pairing,
assignment/orientation/shoulders, profile storage and achievement earning logic are
preserved. The earlier original-position gameplay and A/B menu corrections,
PRESS + / A text, idle A skip, publisher and web installer remain integrated.
No original Xbox game assets, saves or private generated game lifts are packaged.

The static image and footer quads have PC-side verification; their final physical
GPU presentation has not been observed by the developer. No new Switch FPS,
locked-60 or complete-game stability claim is made. Original game rendering,
loading, controls and unchanged functionality remain in the final maintainer
approval checklist. There is no automatic publication or deployment step.
