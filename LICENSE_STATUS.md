# License and distribution notes

This package preserves existing notices rather than assigning a new blanket
license to inherited work.

- Berkeley SoftFloat source and notice are retained under
  **source/softfloat/COPYING.txt** and **licenses/SoftFloat.txt**.
- The libnx notice is included in **licenses/libnx.txt**.
- Notices for MinGW-w64/GCC runtime support used by the Windows setup app are
  included in **licenses/MinGW-w64.txt** and **licenses/GCC-runtime.txt**.
- The reviewed devkitPro Mesa graphics-stack license overview is included in
  **licenses/Mesa-license.html**. Upstream file headers retain their own terms.
- The reviewed PC-port and wotwdecomp repository trees had no project-wide
  license file. They are credited as implementation/semantic references;
  appearing on GitHub does not itself grant a new license to copy or relicense
  their work.

The supplied Switch runtime source also had no project-wide license file.
This packaging does not invent one or claim every file is MIT licensed.
Existing authors' rights and file-level notices remain in effect.

The v1.0.0 web installer includes the compiled port ELF, application metadata/cover, existing public prompt DDS
files, configuration and conversion/validation code. It does not include original
game executables, font containers, disc images, soundtracks or save data. Legacy
Windows setup source remains a development reference, not the official installer.
The relevant controller-guide components retain their BSD-3-Clause notice in
licenses/NX-Controller-Integration-Guide.txt. The browser ZIP writer retains the
Barnyard-NX MIT notice. The deko3d notice is retained in licenses/deko3d.txt.

Original executables, font containers, disc images, game asset archives and
saves are excluded. Setup transforms the player's own compatible files.
Game-specific source is generated locally; the preserved runtime executable
contains the existing compiled native-region implementations.

These are packaging/provenance notes, not certification of permission for all
downstream uses. Anyone copying or relicensing additional upstream material
should establish its applicable terms.
