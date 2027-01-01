# WOTW-NX v1.0.0

This quality-of-life release preserves the
existing native deko3d/JIT engine, four-player gameplay, adaptive difficulties,
55 achievements, profiles, saves and audio.

- One official control scheme: A confirm/B back in menus and pause; original
  Xbox face-button positions in gameplay (Switch B/A/Y/X). Held buttons change
  context safely. Separate Switch/PlayStation release variants are superseded.
- Original WOTW-NX prompt artwork preserved, with visible-size/aspect corrections
  across original guest UI and profiles/settings/achievements/tournament menus.
- Title and idle prompts read **PRESS + / A**. The live runtime text override is
  corrected as well as the executable’s text. A now skips the idle demonstration
  through the same original Start path as +, with no combat-control changes.
- Approved eight-second CRT intro, creator credit and legal sequence. Uses an
  unmodified static image of the first in-game loading screen during remaining
  initialization, without a port bar animation or replay. Native loading is retained.
- Cross-platform web installer for fresh installation and updates, including
  extracted folders and compatible ISO/XISO images in both modes. Disc-based
  update packages omit configuration and user data to preserve existing files
  when merged over `switch/wotw_nx`; folder updates retain migration/backups.
  Processing is local, with
  structural validation, accurate per-stage progress and diagnostic export.
- Installer revision 2 builds the final NRO locally from a compiled ELF, cover
  and application metadata in a background browser worker. No prebuilt NRO is
  downloaded; the result must match the approved runtime byte-for-byte. This is
  ELF-to-NRO generation, not full C/C++ source compilation.
- Permanent path `switch/wotw_nx/wotw_nx.nro`. Updates retain user data/settings
  and back up replaced launcher/executable/font files. No EXE is required.
- Achievements now uses the exact Profiles/Settings footer renderer, including
  Back icon, label coordinates, baseline and texture; original prompt artwork remains.
- Version 1.0.0 and publisher **JohnJames29**; original title and cover retained.
- Complete game-port and installer source are published together. Original Xbox
  game assets and private generated game code are excluded; reproduce the latter
  locally from a compatible owned executable using the supplied build tools.

No guaranteed locked-60-FPS claim is made. Automated/PC validation and remaining
physical-hardware limits are documented in docs/V100_VALIDATION.md.
