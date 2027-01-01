# v1.0.0 corrected controller integration

Reference: https://github.com/JohnJames29/NX-Controller-Integration-Guide
Pinned guide code: 9b14f5b33f9a5c91933bee775736eecbb2ae0fee.
Relevant buttons.h/input_map.h remain unchanged. The exact prompt_fit.py SHA-256 is
d70caa147d2425b3f091ab94b16a6079b25751150d52c18eae56019a352480a2.
It checks the real decoded DDS alpha bounds; its output does not replace the art.

## Original gameplay and menu contexts

The first candidate incorrectly tested mode 4. Executing the original Xbox
predicate at 0x16ED0 over all 256 mode values proves that live gameplay is mode 7
(byte 0x184661). The original pause field is master+0x1C910. MapGuest now uses
these real fields; held face channels defer a change until release. The actual
Xbox analog serializer is tested with that mapping, not a JSON preset.

In combat Xbox A/B/X/Y are physical Switch B/A/Y/X. Pause/front end use physical
A confirm and B cancel. Existing shoulder/chord handling and controller pairing
are byte-identical. The title/demo say PRESS + / A. The live H_FeatureText override (indices 46/156)
uses the same authoritative text as the patched records; this overrides the old
PRESS A slot. During original attract family 5/mode 7, physical A is translated
to the original Xbox Start wire input, matching +. It is release-gated on entry
and reconnection. The original timeout branch was executed to verify family 5;
ordinary combat and pause input remain unchanged.

## Original art and actual visible size

The five public A/B/X/Y/D-pad DDS files remain byte-identical to the baseline.
The installed assets were inventoried across 124 XMF texture containers: all five
standalone button resources resolve to these payloads. Unknown art is never
arbitrarily reinterpreted as a button.

The previous tests only checked square 45-unit quads. That cannot prove visible
size or stop the guest 4:3 UI transform stretching a glyph at 16:9. The corrected
path measures alpha-visible bounds, including the bilinear filtering fringe,
and fits a uniform 41-pixel ink height in the 720p layout. Transparent insets,
letter/ring styling and texture aspect are preserved. At 1080p the height is 61.5.
Integer pixel coverage varies by at most the documented rasterization tolerance.

Host settings/profiles and the tournament atlas use the same fit. The achievements
page now appends the exact Profiles/Settings footer renderer, including its font
texture, Back icon/label positions and baseline. Sixty exact-quad comparisons
check that alignment across 640/1280/1920 widths. Verified full button quads in the guest UI are corrected after its original
coordinate transform. Partial/cropped art, unrelated textures and 3D draws are
left alone. Mip chains remain 32/16/8. Busy labels shrink without shrinking icons.

219 pixel-raster checks sample the actual production atlas/host quads with
bilinear filtering at widths 640/1280/1920, in addition to layout, guest-quad and
input tests. This is stronger than checking texture dimensions or quad width.

Street12's real glyph/context implementation and PES18's real prompt and menu
implementation were reviewed read-only, alongside the guide’s input-mapping,
button-prompts and port studies. No code or art from those ports was copied.
Their useful principle is one input/prompt context and aspect-preserving sizing;
their engine-specific hooks are not interchangeable with WOTW's guest runtime.

Guide limits: prompt_fit.py measures source alpha, not final screen transforms,
bilinear sampling or game state. Its optional DDS writer emits BGRA, not the
required three-mip DXT5 chain. Original DDS preservation avoids re-encoding.
The guide’s unrelated pairing/shortcut features were not applied.

No physical controller or Switch GPU presentation was tested in this session.
The corrected candidate requires the single integrated maintainer acceptance.
