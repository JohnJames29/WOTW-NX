# WOTW-NX r21 compatibility investigation

Date: 15 October 2026. Windows setup version: 2.1.0.0.

## Finding and fix

The supplied Banquet file is valid. It is byte-for-byte identical to
GFX/BANQUET/OBJECTS.xmf extracted from the local Xbox disc image supplied with
the project. It is not a truncated copy of the larger file.

The old installer rejected it at the exact-size comparison in
tools/windows_setup/installer_core.cpp, before checking its hash or structure:
the manifest expected 675,080 bytes, while the disc file has 651,080.

The working asset manifest was taken from a PC-prepared installation. It
contains an extra MEAT object in 13 arenas. The PC port's
[arena injection tool](https://github.com/shihabal3amri/tom-jerry-war-of-the-whiskers-pc/blob/d6d980119df444700a7bbf66d548646a7f5ddcb4/port/tools/inject_meat.py)
adds Kitchen's WPH2 mesh/materials/textures under that name. Every other required
asset and the original executable matched the local disc exactly. This is an
asset preparation mismatch; the evidence does not establish a different retail
executable revision.

The updated installer recognizes the verified original arena inputs, validates
their complete content and XMF structure, and performs that conversion using
the user's own verified Kitchen asset. Each result must match the working
manifest's exact length and SHA-256. Previously supported assets take the
unchanged copy path. Original and prepared arena files can be mixed.

## Supplied file examination

| Property | Supplied/disc file | Previous working file |
| --- | --- | --- |
| Size | 651,080 | 675,080 |
| Signature | XMF1, little endian | XMF1, little endian |
| Instances / objects | 63 / 63 | 64 / 64 |
| Materials / textures | 38 / 37 | 41 / 40 |
| Header size | 48 | 48 |
| IXMF offset / length | 48 / 5,296 | 48 / 5,380 |
| OXMF offset / length | 5,344 / 63,040 | 5,428 / 64,732 |
| RXMF offset / length | 68,384 / 3,044 | 70,160 / 3,284 |
| TXMF offset / length | 71,428 / 1,408 | 73,444 / 1,528 |
| IDSF offset / length | 72,836 / 4 | 74,972 / 4 |
| FXMF offset / length | 72,840 / 578,240 | 74,976 / 600,104 |

Supplied SHA-256:

    6b265e7699f80ba85e53c7727f94c155c5da49dbda088c4226999a2fea3a54a7

Previous working / canonical converted SHA-256:

    8472df5f72fd26d89edb5b509b73ba8b2bfe940ea6789c09eccb6d5b66d57549

Section lengths account for the entire supplied file exactly. The native
validator also walks instance/object/part/material/texture references, index
ranges and vertex resource references, and checks the complete texture mip
and palette extents. Conversion reproduces the canonical file exactly.
All 13 disc arena conversions reproduced their respective working files.

## Supported content and validation policy

- Original Xbox disc asset profile from the available USA-labeled disc image.
- Existing working PC-prepared asset profile, including mixed original/prepared
  arena sets and either verified Kitchen donor.
- The same verified Xbox executable revision as before:
  af24eb1094ea69e66ae256d3da5f53f314109533f5f117e764311afb5970d7c9
  (1,572,864 bytes; XBEH, certificate title ID 4e4b0001).
- The five previously recognized patched executable variants and the original
  or Switch-artwork font remain recognized; see SUPPORTED_FILES.md.

No additional retail executable code revision, region, or console platform is
claimed as supported. Address-specific native hooks and control/message patches
still require verified executable code. A structurally valid unknown asset is
reported as unverified and refused. A different hash alone is not labeled
corruption; broken lengths/tags are distinguished from unfamiliar intact
containers. Header checks cannot prove arbitrary unknown payload integrity.

## Diagnostics and installation safety

The GUI now has **Export diagnostics...** after an attempt. CLI users can pass
**--diagnostics report.json** and **--source-dir --verify-only**. The read-only
mode validates all required inputs and all necessary conversions without making
an installation. Reports inventory the executable plus all 453 required assets,
with relative game paths, sizes, digests, expectations and failure categories.
They include no personal source/output paths, account names, saves or asset
contents, and are not sent anywhere.

Missing inputs, incorrect folder selection, invalid/truncated structures,
unsupported content, conversion failures and filesystem failures are identified
separately. Full validation and conversion occur before staging. The staged
copy is rehashed, canonical outputs are checked again, and the existing
installation is retained until replacement succeeds.

The original installer and source/release ZIPs were preserved in the workspace's
preserved-known-good folder. Original game sources and attachments were not
modified. All 102 runtime source files and the embedded runtime/settings remain
unchanged. The only added transformation operates on staged arena copies.

## Test results and limits

See validation/compatibility_tests.json for the final executable hash and
machine-readable results. Tests execute the actual Windows EXEs, including the
preserved installer as a reference, rather than relying only on compilation. The final build passed 47 native
invocations. A clean rebuild from the packaged source and included retained
runtime produced the identical setup EXE; see validation/source_rebuild.json.

- Complete original-disc and working-prepared installations in both control
  layouts produce byte-identical files to the old installer's working output,
  except the updated INSTALL.md guide. This includes graphics, music, effects,
  executable/font patches, NRO, control configuration and original backups.
- The supplied Banquet file works with the prepared Kitchen donor; the complete
  mixed-source installation also matches the reference output.
- All 13 conversions reproduce canonical digests with the native C++ converter.
- Nested game folders, mixed case, spaces and Unicode paths pass.
- Updates retain settings, saves and extra files.
- Truncated XMF tails/headers, impossible section lengths and truncated
  executables are rejected. Unknown well-formed arena/font/executable content
  and missing assets are rejected without changing the destination.
- Missing music folders produce the full list of missing required music files.
- Native staged-copy and conversion fault injection leave the prior installation
  intact and clean up staging.
- Diagnostic export content and GUI construction/export-button availability
  pass. Manual interaction with the save dialog was not separately tested.
- No external Python/C++ runtime DLL is required by the EXE; imports are Windows
  system libraries and Universal CRT components available on Windows 10/11.

No new Switch hardware session was run. Matching the complete known-good output
is strong regression evidence, but does not replace hardware playtesting of
loading, rendering, audio, controllers or multiplayer.

Only the affected user's Banquet file was supplied. Their complete game dump
has not been validated. To establish it, run the new EXE's read-only inventory
against that dump: default.xbe and the other 452 assets are required, including
GFX/KITCHEN/OBJECTS.xmf, GFX/SFX/FONT.xmf, the remaining arena files, animations,
all music and all sound banks. Exported diagnostics can identify exactly which
remaining inputs differ without sharing personal folders or game data.
