# 🐱 WOTW-NX

**Unofficial Nintendo Switch homebrew port of Tom and Jerry: War of the Whiskers (Original Xbox)**, featuring **stable 60 FPS gameplay, four-player local multiplayer, expanded tournament modes, and achievements!**

I originally started this project because I wanted to enjoy Tom and Jerry: War of the Whiskers on my Nintendo Switch, both solo and with friends.

After extensive development, testing, and optimization, WOTW-NX has become a complete and fully playable Nintendo Switch port, with several additions that expand on the original game.

**📦 [Download the Latest Release](https://github.com/JohnJames29/WOTW-NX/releases/latest)**

## 🎮 Features

- Original Xbox gameplay on Nintendo Switch.
- Local multiplayer for up to four players.
- Support for single Joy-Con, Pro Controller, and handheld controls.
- One control scheme: A selects and B goes back in menus; + or A continues from the title screen; gameplay preserves the original Xbox control layout and physical button positions.
- Original game characters, arenas, music, and sound effects.
- Saving and loading game progress with up to four save profiles.
- Expanded tournament modes, achievements, and difficulty levels.
- Optimized ARM64 JIT and deko3d rendering.

## 🚀 Performance

WOTW-NX delivers smooth gameplay thanks to its optimized ARM64 JIT and deko3d renderer.

- **Stable 60 FPS** at 720p handheld and 1080p docked.
- **No overclocking required!**
- Smooth gameplay even during demanding four-player matches.
- Optimized graphics rendering and CPU performance.
- SaltyNX FPS monitoring support.

**Performance has been tested on a Nintendo Switch OLED, maintaining approximately 60 FPS (59.9–60.3 FPS) without noticeable drops.**

## 🏆 Tournament Modes

Alongside the original Classic Tournament mode, WOTW-NX includes two additional modes:

- **Elimination Tournament:** Compete in knockout brackets with up to 32 participants.
- **League Tournament:** Compete in a league format with standings and match progression.

Tournament features include:

- Melee, Team, and Tag configurations.
- Up to 32 tournament participants.
- Custom participant names.
- **32 player colors to choose from.**
- Hot-seat multiplayer for larger tournaments.
- Tournament progression and results tracking.

## 🎖️ Achievements

WOTW-NX includes **55 achievements**, based on the [RetroAchievements set](https://retroachievements.org/game/21156).

- All 55 achievements supported.
- In-game achievement unlock notifications.
- Dedicated Achievements menu under Options.
- Achievement progress saved separately for each profile.
- Recognition of eligible accomplishments from existing saves.

## 🤖 Difficulty Levels

Five difficulty levels are available:

- Easy
- Medium
- Hard
- **Extreme**
- **Unfair**

Extreme and Unfair feature smarter CPU opponents with improved attacking, defending, counterattacking, movement, and combat decisions.

## 📥 Installation

**You must provide your own compatible original Xbox game files. Game assets are not included in this release.**

1. Open the **[Web Installer](https://johnjames29.github.io/WOTW-NX/)** on Windows, macOS or Linux.
2. Choose **Fresh install**, then select a compatible ISO/XISO or extracted Xbox game folder.
3. Follow the installer to build the NRO and prepare your game files locally in your browser. Nothing is uploaded, and no Windows EXE is required.
4. Download the ZIP and copy its `switch` folder to the root of your Nintendo Switch microSD card.
5. Launch `switch/wotw_nx/wotw_nx.nro` through the Homebrew Menu.

An offline web-installer package is also available on the **[Releases Page](https://github.com/JohnJames29/WOTW-NX/releases/latest)**. See [INSTALL.md](INSTALL.md) for detailed instructions.

## 🔄 Updating

1. Back up your complete existing installation, including saves, profiles and settings.
2. Open the **[Web Installer](https://johnjames29.github.io/WOTW-NX/)** and choose **Update**.
3. Select your existing installation folder, or compatible original Xbox files in ISO/XISO or extracted form.
4. Copy the generated files over your existing `switch/wotw_nx` folder, replacing matching files while keeping your saves and settings. To migrate from a differently named folder, select that existing installation in the installer.

**Important:** Do not delete your existing game directory before updating. Disc-based updates omit saves and settings so your existing files remain in place.

## ❤️ Credits

This project uses [shihabal3amri's Tom and Jerry: War of the Whiskers PC port](https://github.com/shihabal3amri/tom-jerry-war-of-the-whiskers-pc/releases) as the foundation for the Nintendo Switch version.

Full credit for the original PC port goes to its author and contributors.

The achievement system is based on the community-created [RetroAchievements set](https://retroachievements.org/game/21156).

Special thanks to the Nintendo Switch homebrew community and everyone who contributed to the tools and resources that made this project possible.

## ⚠️ Disclaimer

WOTW-NX is an unofficial fan-made Nintendo Switch port and is not affiliated with, authorized by, or endorsed by Nintendo or the original game's rights holders.

All original game assets, characters, trademarks, and intellectual property belong to their respective owners.

Users must provide their own lawfully obtained original game files.

**WOTW-NX IS FREE AND NOT FOR SALE.**

---

**Enjoy Tom and Jerry: War of the Whiskers on Nintendo Switch! 🐱🐭**
