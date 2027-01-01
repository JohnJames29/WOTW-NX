# Credits and provenance

- **shihabal3amri and contributors** —
  [Tom and Jerry: War of the Whiskers PC port](https://github.com/shihabal3amri/tom-jerry-war-of-the-whiskers-pc/releases).
  Foundation and implementation reference. Historical commit
  d6d980119df444700a7bbf66d548646a7f5ddcb4 supplied function address candidates.
  Native region semantics were generated from the user-supplied Xbox executable.
- **cohaereo and contributors** — [wotwdecomp](https://github.com/cohaereo/wotwdecomp),
  commit 0a0e1b22b2f3367e7ad9b932d6271c56aa8f312f. Semantic math/RNG reference.
- **givethesourceplox and contributors** —
  [bully-NX 0.0.2](https://github.com/givethesourceplox/bully-NX/releases/tag/0.0.2),
  commit 0c820e2727699c435006f2aad9738df2de29bc47. Architecture reference.
- **ZenoArrows and contributors** —
  [The Simpsons Hit and Run v0.6.1](https://github.com/ZenoArrows/The-Simpsons-Hit-and-Run/releases/tag/v0.6.1),
  commit 18f9b4e30b982e15db7ee91ab54af45495e83e9b. Switch control mapping reference.
- **John R. Hauser / University of California** — Berkeley SoftFloat 3e.
- **devkitPro, switchbrew/libnx, Mesa and associated contributors** — toolchain,
  homebrew interfaces, graphics stack and libraries.
- **MinGW-w64 and GCC contributors** — compiler and runtime support for the
  standalone Windows setup app. Its Windows SHA256/file interfaces come from
  the operating system. OpenSSL is used only by the Linux setup test driver.

The original game, characters and related intellectual property belong to
their respective owners. This is an unofficial community project.

The launcher cover was provided by the project maintainer; its game artwork
belongs to the respective owners. The Switch prompt graphics use new simple
interface shapes and lettering. Retail executables, source game font containers,
music and sound assets are excluded from public downloads.

The Switch runtime is a separate compatibility/JIT branch, with Switch
platform, renderer, audio and performance adaptations. The public source omits
generated game routines; a local generator recreates them from a matching
user-supplied executable.

v1.0.0 integration:
- JohnJames29's NX Controller Integration Guide, commit 9b14f5b33f9a5c91933bee775736eecbb2ae0fee: BSD-3-Clause input tables and exact prompt_fit.py validation tool. Existing WOTW-NX prompt artwork is preserved; no replacement Kenney glyphs are installed.
- Barnyard-NX web installer: MIT Blob/CRC ZIP writer and reliability reference. Its full web licence notice is in licenses/Barnyard-web-MIT.txt; no OpenToshi engine code was copied.
- PES18-NX: visual/UX reference only. STREET12-NX: install/update workflow reference. No game artwork, music, generated characters or code from their games is shipped in the WOTW web site.
- Startup CRT design: HTML supplied by the maintainer, adapted for WOTW-NX and the approved eight-second sequence. Original file preserved in the development checkpoint.
