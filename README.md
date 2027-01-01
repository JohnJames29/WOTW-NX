# WOTW-NX v1.0.0

Unofficial Nintendo Switch homebrew port of **Tom and Jerry: War of the Whiskers (Original Xbox)**, with four-player local multiplayer, expanded tournaments, four independent save profiles and 55 achievements.

This project began with the goal of enjoying the game on Switch, solo and with friends.

**[Open the web installer](https://johnjames29.github.io/WOTW-NX/)** · **[Download v1.0.0](https://github.com/JohnJames29/WOTW-NX/releases/tag/v1.0.0)**

v1.0.0 is a quality-of-life update to the existing working port: one control scheme, consistent prompts, a new startup presentation and a local web installer. The optimized ARM64 JIT, native deko3d renderer, combat, adaptive AI, audio, progression and controller-pairing implementation are preserved.

## What changes

- **One official control scheme:** menus use A to confirm and B to cancel. Gameplay keeps the original Xbox button positions: Xbox A/B/X/Y become Switch B/A/Y/X. Existing shoulders, combinations, sticks and pairing are retained.
- **Matching prompts:** existing WOTW-NX artwork is preserved byte-for-byte, with consistent true-size footer glyphs sharing the runtime input table. Held face buttons keep their meaning until released when the context changes.
- **Startup:** the owner's eight-second CRT power-on, intro, JohnJames29 credit and WOTW-NX legal notice, then an unmodified static image of the game’s first loading screen while the port finishes initialization, with a one-shot handoff to the game. Both title states say **PRESS + / A**. Publisher metadata is **JohnJames29**.
- **Web installer:** prepare compatible extracted Xbox folders or ISO/XISO images locally in a browser. Windows, macOS and Linux; no Windows EXE requirement. Fresh installation and preservation-focused updates use the same installer.

## Existing features retained

- One to four local players; Pro Controller, paired Joy-Cons, sideways single Joy-Cons and handheld play.
- Working native Change Grip/Order applet and controller assignments.
- Original characters, arenas, skins, music, sound, combat and Challenge Mode.
- Easy, Medium, Hard, Extreme and Unfair; adaptive expert combat on the last two tiers.
- Classic, Elimination and League tournaments; Melee, Team and Tag Team, hot-seat play, up to 32 participants, names, 32 player colours, brackets and standings.
- All 55 achievements, notifications, per-profile achievement progress and recognition of eligible existing accomplishments, based on the [RetroAchievements set](https://retroachievements.org/game/21156).
- Four renameable profiles, independent saves, unlocks and learned AI models.
- Existing 720p handheld / 1080p docked deko3d rendering, stock-clock configuration and optional SaltyNX monitoring.

The previous public release was reported hardware-tested at approximately 60 FPS. v1.0.0 preserves that engine. Developer validation uses PC/ARM64 tests; no new physical Switch measurements or guarantee of locked 60 FPS are claimed. See [validation results](docs/V100_VALIDATION.md) for scope and limits.

## Install or update

Use the **[web installer](https://johnjames29.github.io/WOTW-NX/)** on Windows, macOS or Linux. No Python or Windows EXE is required: all selected game files are processed locally in your browser. For an offline copy, extract `WOTW-NX-v1.0.0-web-installer.zip` and run `python serve.py` (`py -3 serve.py` on Windows or `python3 serve.py` on macOS/Linux), or use another local static HTTP server.

Fresh installs and updates accept an extracted Xbox game folder or compatible ISO/XISO. Updates can also use the existing installation folder to retain and migrate its user files. An update from original Xbox files omits configuration and saves: copy it over the existing `switch/wotw_nx` folder without deleting that folder first. Back up the complete installation before updating. See [INSTALL.md](INSTALL.md).

The permanent application is `switch/wotw_nx/wotw_nx.nro`. Do not update by copying only the NRO: v1.0.0 also prepares the executable's prompts and verifies its existing font artwork. No original Xbox executable, font container, music, disc image or game assets are included in these downloads.

[Controls](CONTROLS.md) · [Configuration](CONFIGURATION.md) · [Compatible files](SUPPORTED_FILES.md) · [Build](BUILDING.md) · [Release notes](RELEASE_NOTES.md) · [Single acceptance test](docs/V100_ACCEPTANCE.md) · [Validation](docs/V100_VALIDATION.md) · [Rollback](ROLLBACK.md)

## Credits

Built on [shihabal3amri's PC port](https://github.com/shihabal3amri/tom-jerry-war-of-the-whiskers-pc/releases), with credit to its author and contributors, the original game's creators, devkitPro/libnx, deko3d and the homebrew community. See [CREDITS.md](CREDITS.md) and retained file-level licences.

Both the [game source](source/) and [web installer source](web/) are available in this repository and the source release archive. See [BUILDING.md](BUILDING.md) for regeneration and build instructions. Old layout-specific installation packages are superseded by the unified scheme.

**WOTW-NX is free and not for sale.** It is unofficial and is not affiliated with or endorsed by Nintendo or the original game's rights holders. Supply your own lawfully obtained compatible game files.
