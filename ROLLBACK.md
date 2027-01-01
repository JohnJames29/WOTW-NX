# Rollback from v1.0.0

Close the game. Restore the complete installation backup taken before the update; this preserves matching NRO, executable, font, profiles and settings. Do not mix an older NRO with v1.0.0 prompt files.

For an update made from an existing installation folder, `.wotw-update-backup/pre-v1-<hash>/` also retains the replaced launcher as `.nro.bak` plus its matching default.xbe and FONT.xmf. Restore these three to their original locations if required. Updates made from an ISO/XISO or original Xbox folder cannot back up your old Switch files; use your own complete pre-update backup. Keep the existing `_PROFILES`, `_SAVES` and settings; no save schema changed. Your selected source is never modified by the web page.

A protected v0.94.1 release and source checkpoint remain in the development workspace, and earlier public releases remain available on GitHub. Prefer your own complete pre-update installation backup for an exact rollback.
