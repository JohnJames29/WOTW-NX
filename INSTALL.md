# WOTW-NX v1.0.0 installation

Back up the complete working installation before copying anything. Close the game first. Never delete your saves or original Xbox files.

## Web installer

Open the [official web installer](https://johnjames29.github.io/WOTW-NX/) on Windows, macOS or Linux. It processes your files entirely in your browser; it never uploads game files and requires no Windows EXE or Python installation. For an offline copy, extract the web-installer ZIP and run `python serve.py` (`py -3 serve.py` on Windows or `python3 serve.py` on macOS/Linux). Do not open `index.html` directly with file://: browsers restrict its local module, manifest and WebAssembly requests. A standard local static HTTP server also works.

### Fresh installation

1. Choose **Fresh install**.
2. Choose the Xbox game folder containing the executable and GFX, AUDMUSIC and AUDSoundFX, or choose an uncompressed compatible **ISO/XISO**. Disc images are identified by XDVDFS content, not their extension. They are extracted/prepared locally; the Switch does not mount disc images.
3. Review validation messages, then choose **Create SD-card ZIP**. Your browser builds the NRO from the verified compiled ELF, cover and application metadata, then prepares your Xbox files. It does not download a prebuilt NRO or compile the game’s C/C++ source. The progress bar reports actual work in the displayed stage. An error stops package creation without changing your originals.
4. Extract the downloaded ZIP. Copy its `switch` directory to the SD-card root.
5. Launch through full-memory Homebrew Menu/title override. Version metadata displays **1.0.0**.

Expected structure:

```
switch/wotw_nx/wotw_nx.nro
switch/wotw_nx/default.xbe
switch/wotw_nx/wotw.ini
switch/wotw_nx/game/GFX/
switch/wotw_nx/game/AUDMUSIC/
switch/wotw_nx/game/AUDSoundFX/
```

There is one control scheme. A new `control_style.json` is unnecessary; an existing file is preserved for rollback and ignored by v1.0.0.

### Update or migrate an older folder

1. Back up your complete current installation, especially `_PROFILES`, `_SAVES`, settings and the working NRO.
2. Choose **Update**, then select that existing game installation folder. Do not select your entire SD card or only its `game` subfolder. Alternatively, use an ISO/XISO or original extracted Xbox folder as described below.
3. The installer validates and prepares the executable/font, installs the new NRO, reuses game assets and copies all other selected user files unchanged. Existing `wotw.ini`, profile data, achievements, tournaments, learned models and original backups are retained. When replacing an older launcher, it also retains that launcher (with a `.bak` extension), matching executable and font below `.wotw-update-backup`.
4. Copy the downloaded ZIP contents to the SD-card root. It always targets `switch/wotw_nx`. For an old differently named folder, this creates a complete migrated copy; it does not delete the old folder.
5. After verifying the update, rename any other old `.nro` launchers to `.nro.bak` to avoid duplicate Homebrew Menu entries. Keep the old data and backup until satisfied. A ZIP cannot remove old launchers automatically.

Use the complete updater to keep the release’s executable/font/runtime consistent. The corrected NRO also guards and updates known title/demo text in guest memory, so an older prepared title cannot silently keep the A-only prompt. Do not reset saves or re-extract all your Xbox assets to update a valid existing installation.

### Update using an ISO/XISO or original Xbox folder

1. Back up your complete existing installation. Choose **Update**, then **Browse disc image** for a compatible ISO/XISO, or **Browse folder** for original extracted Xbox files.
2. Create the update ZIP. It contains the current NRO, prepared executable and game assets, but **no default configuration, saves, profiles, achievements or learned models**. The source is validated and prepared using the same compatibility checks as a fresh install.
3. Copy the ZIP contents **over the existing `switch/wotw_nx` folder**, replacing matching files. **Do not delete or empty the existing folder first.** Files omitted from the ZIP remain in place, preserving your settings and progress.
4. A disc image cannot supply or back up your Switch saves. If your current installation uses a differently named folder, use the existing-installation update method above to migrate its user data instead. Keep your backup until the update is verified.

## Startup and controls

After the eight-second CRT sequence, an unmodified static image of the game’s first loading screen covers remaining texture/port initialization. There is no port-generated bar animation or extra timer. The game takes over once on its first draw; this cover does not replay during later loading. The title reads **PRESS + / A**, and either button advances. Other menus use **A** to confirm and **B** to go back. Gameplay face-button positions, shoulder functions and pairing remain as before. Existing + actions, including pause/start-match where shown, remain available. See CONTROLS.md.

## Errors and diagnostics

Missing files, malformed/truncated containers, unsupported loaded executable revisions, failed conversion and damaged installer payloads stop packaging with a specific message. **Save diagnostic report** exports version, relative required paths and checks, without absolute computer paths or uploaded data. A different hash alone does not label an asset corrupt.

Compressed CISO images, non-Xbox platforms and executable revisions with different loaded code/data are unsupported. Preserve the source and use the compatibility notes rather than forcing a failed check.
