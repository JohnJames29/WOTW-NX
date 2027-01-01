# WOTW-NX v1.0.0 controls

One official scheme replaces the separate Switch and PlayStation-layout downloads.

## Menus, profiles, settings, achievements and pause

**A confirms/selects. B goes back/cancels.** The title screen and idle demo both show **PRESS + / A**; either physical + or A opens the profile selector. During the idle demonstration, A uses the same original Start channel as + to leave the demonstration normally; the following title/profile flow is unchanged. A held when the demonstration starts or a controller reconnects must first be released. Explicit + actions such as starting a configured match and pausing remain +.

## Gameplay — full controllers

The original Xbox face-button positions are retained:

| Original Xbox | Physical Switch |
|---|---|
| A, bottom | B, bottom |
| B, right | A, right |
| X, left | Y, left |
| Y, top | X, top |
| Start | + |
| Back | − |

L switches teammates when Tag Team permits it. R blocks. ZL + ZR together use the original Taunt/Rage action and its original conditions. Sticks, movement, combinations and remaining shoulder handling are unchanged from the working release. No separate control-style selection is required.

Context changes use the guide's release-safe mapper: a held face button keeps its previous meaning until the affected buttons are released. The guest button pictures derive from that same applied table. Menus and pause are detected from the original front-end/live-game and pause state; no timing guesses select the layout.

## Sideways single Joy-Cons

Existing orientation handling is retained. Interpret A/B/X/Y by their face positions **while holding the Joy-Con sideways**, not its upright labels. For menu confirm, the existing oriented A channel is the left Joy-Con's printed down arrow or the right Joy-Con's printed X; cancel is its oriented B channel (printed left arrow / A respectively).

The logical left shoulder (SL for the supported orientations) tags on solo release, the right shoulder (SR) blocks immediately, and both together Taunt/Rage. A chord consumes partial releases until both shoulders are neutral, preventing an accidental tag. Existing stick rotation, assignment, reconnection and native pairing are untouched.

## Prompts

The existing WOTW-NX prompt DDS artwork is retained byte-for-byte: no replacement glyphs, recolouring or re-encoding. The exact published `tools/prompt_fit.py` checks the decoded artwork's visible bounds. DXT5 mip levels remain 32, 16 and 8 pixels. Standalone prompts in the original guest UI and in settings, profiles, achievements and tournament menus share a **41-pixel visible height at 720p** (61.5 at 1080p). Bounds include the actual bilinear alpha fringe. Texture quads can differ to preserve the artwork’s proportions and transparent insets; they are not forced into stretched rectangles. Busy footers fit labels/spacing without shrinking their buttons. Achievements uses the same footer renderer as Profiles and Settings, so its Back icon and label have identical positions and baseline. See docs/V100_CONTROLLER_GUIDE.md for validation and limits.
