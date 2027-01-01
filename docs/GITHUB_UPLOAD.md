# Historical upload instructions

The instructions below describe r20. For r26, use only the consolidated
final-polish candidate and complete source ZIP named in README.md. r25 is the
hardware-tested rollback baseline. r26 still needs physical evaluation; do not
label its Switch performance as verified. No release is published automatically.

# Upload to GitHub

1. Extract **WOTW-NX-source-upload.zip** and upload/commit the contents of its
   WOTW-NX folder to the source repository. This includes README, source, tools,
   docs, notices and .gitignore. Git or GitHub Desktop can upload the directory.
2. Create a draft release named **WOTW-NX r20 Experimental**, tag **r20**.
3. Attach both player ZIPs as release assets:
   - WOTW-NX-r19-PlayStation-layout.zip
   - WOTW-NX-r20-Switch-controls.zip
4. You can also attach the source ZIP for convenient downloading. GitHub's
   automatic source archive covers only files committed in the repository.
   **Setup-WOTW.exe** can be attached as a standalone setup download; it is
   already included in both player ZIPs.
5. Copy RELEASE_NOTES.md into the release description and mark it as a pre-release.

Both player ZIPs contain the full .nro, standalone Windows setup app,
recommended new-install settings, new prompt artwork and instructions.
Players add their own matching default.xbe/game files and run the EXE on
Windows. The included Python script is an alternative for Linux/macOS.

Keep the older private r19/r20 update bundles out of the public upload: those
contain original/patched game executables and FONT.xmf. Keep generated routines,
original backups and local assets out of the source repository as listed in
.gitignore. LICENSE_STATUS.md records the inherited provenance/license situation.
