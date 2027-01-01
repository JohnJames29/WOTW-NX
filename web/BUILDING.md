# WOTW-NX v1.0.0 web installer

This directory is a static, local-processing installer. No upload endpoint, account,
external font, analytics, game-art host or remote game-file service is used.
The stripped compiled ELF, NACP, cover and five prompt DDS files are pinned in release.json. The browser generates wotw_nx.nro in a background worker; it never downloads a prebuilt NRO. It does not compile C/C++ source.
Selected Xbox files remain in browser File/Blob objects; the ZIP writer processes
CRC in bounded chunks and downloads a Blob. No original game bytes are in this site.

From the source root, after rebuilding the NRO:

```sh
python tools/update_web_release.py --nro build/wotw_nx.nro --elf build/wotw_nx.elf
python web/serve.py
```

The local server binds only 127.0.0.1. It rejects POST requests and serves only this
installer directory. Python is optional for a hosted installation; it is one way
to preview the static site offline. Any ordinary static HTTP host also works.
The official site is https://johnjames29.github.io/WOTW-NX/.

## WebAssembly regeneration

The committed codec is built with Emscripten **7.0.5**. From the source root:

```sh
em++ -std=c++17 -O2 -fexceptions -Isource -Itools/windows_setup \
  web/wasm_bridge.cpp tools/windows_setup/xmf_compat.cpp \
  source/runtime/platform/host_menu.cpp source/runtime/assets/xmf_texture.cpp \
  -sMODULARIZE=1 -sEXPORT_ES6=1 -sALLOW_MEMORY_GROWTH=1 \
  '-sEXPORTED_FUNCTIONS=["_malloc","_free","_inspect_asset","_convert_arena","_normalize_arena","_result_data","_result_size","_result_error","_preview_image","_preview_width","_preview_height"]' \
  '-sEXPORTED_RUNTIME_METHODS=["UTF8ToString","HEAPU8"]' -o web/xmf-codec.js
```

The bridge reuses the existing production XMF graph/mip validator and arena
converter. An already-normalized MEAT resource is validated and left alone.
Loading artwork is decoded from selected local assets into a local Blob URL;
it is never supplied by this server.

## Validation and limits

`node --test web/tests/core.test.js web/tests/nro-builder.test.js` runs format/path/ZIP unit tests. The retained
developer integration tests require owned game fixtures, a native comparator and
Playwright/Chrome at their documented development paths. They are not standalone
full-game emulators. See docs/V100_VALIDATION.md for the tests actually executed.

The executable profile checks loaded section layout and hashes because the runtime
uses fixed game addresses; unused header metadata may differ. Asset containers
are validated structurally, not whole-file-whitelisted. Missing-name aliases use
exact content identity solely to prove that an existing resource is equivalent.
The supplied compatibility.json contains metadata/signatures, never game bytes.

XBD files validate embedded XMF sections and bounded CXBD/JXBD/SXBD animation
sections. Observed XAD versions 3 (DAX) and 2 (DAB) validate declared lengths.
Audio banks have format-appropriate minimum sizes; changed opaque asset sizes
produce warnings. Obsolete vssver.scc source-control metadata is optional and
copied when present. These checks do not prove semantic correctness of every
changed animation or audio sample in an unknown dump.

Updates can select an existing installation. They copy user data and settings unchanged
and retain replaced launcher/executable/font files under .wotw-update-backup.
The browser never deletes or writes the selected source. A ZIP cannot remove old
Homebrew Menu entries, so old separately named launchers must be renamed to .bak
after successful migration.

Updates also accept original extracted Xbox folders and compatible ISO/XISO images.
These source-only update ZIPs contain prepared game files and the runtime but no
configuration or user data. Merge them over the existing switch/wotw_nx folder
without deleting it first. A disc image cannot migrate or back up Switch saves;
use the existing-installation option to migrate a differently named folder.

ZIP output is limited to less than 4 GiB and fewer than 65,535 entries. Normal WOTW
packages fit comfortably. Modern browser File/Blob, WebAssembly, Web Crypto and
directory selection support are required. Chrome, Firefox and WebKit engines
were tested on the development PC, including real package downloads. Actual
macOS, Linux, Safari and mobile OS acceptance remain unverified.
