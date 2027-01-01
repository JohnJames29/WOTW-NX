# v1.0.0 publication workflow

The maintainer approved publication of v1.0.0. This document records the
release procedure; future releases still require maintainer approval.

The prepared repository contains the current public game-port source under
source/, build/conversion tools under tools/, and the complete installer source
under web/ (including wasm_bridge.cpp and its production converter dependencies).
The separately staged website archive includes the matching NRO payload.
The prepared repository also includes that same web/payload/wotw_nx.nro; its
narrow .gitignore exception allows this verified payload while keeping other
builds excluded. The source ZIP omits the binary and documents regeneration.

After maintainer acceptance and explicit approval:

1. Review repository-ready/ against the existing repository. Preserve Git history;
   do not replace its .git directory or unrelated maintainer files. README combines
   the previously reviewed local and GitHub content. Do not copy private game
   assets, generated_regions.inc, saves or development caches into Git.
2. Upload/review the staged source changes. The source ZIP omits the generated
   game-specific lift; tools/prepare_native.py reproduces it from owned files.
3. Use release/RELEASE.md as the v1.0.0 release body. The prepared release assets
   are wotw_nx.nro, the source ZIP, web-installer ZIP and SHA256SUMS.txt. Check the
   recorded hashes before creating/tagging the release.
4. Deploy the unpacked web-installer archive only after approval. It includes
   matching payload hashes; do not mix it with an older cached NRO/manifest.
5. Do not publish backups, private owned-game test ZIPs, local logs/screenshots or
   the internal staging/rollback folders as game distributions.

The original compatible Xbox files remain required; no copyrighted game assets
are included in the public release. Existing save/settings backups should be kept.
