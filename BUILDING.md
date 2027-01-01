# Building WOTW-NX v1.0.0

Use devkitA64, libnx, deko3d and the Switch EGL/GLES portlibs, plus Python 3. The prepared release was compiled with devkitA64 GCC 16.1.0. Existing SDKs are sufficient; no console access or extra clock utility is needed. Install the included development requirements before generating source or running PC tests; Capstone is required by the lift generator, while Unicorn/Pillow/NumPy support the documented validation and asset tools.

Original Xbox game files and game-derived generated regions are excluded from the public source. Generate locally from your compatible original executable, then build:

```
python -m pip install -r requirements-dev.txt
python tools/prepare_native.py --xbe path/to/default.xbe
python tools/build_switch_native.py --devkitpro C:/devkitPro --portlibs C:/devkitPro/portlibs/switch --out build --jobs 2
```

Use the corresponding SDK paths on macOS/Linux. Output: `build/wotw_nx.nro`, `.elf`, `.map`, `.nacp` and `build.json`, version 1.0.0. There is one unified build; no `--style` option or post-build instruction swapping. The Makefile also supports the normal devkitPro environment. The committed shader data is unchanged; use tools/compile_shaders.py only after shader edits.

## Installer and startup authoring

The static `web/` directory is the official installer implementation. After a source rebuild, use `python tools/update_web_release.py --nro build/wotw_nx.nro --elf build/wotw_nx.elf` to strip/pin the compiled ELF, cover and NACP inputs and the expected browser-built NRO hash. The helper first checks that native elf2nro recreates the reference NRO byte-for-byte. Pass --devkitpro for a non-default SDK path. This does not publish anything. Run `python web/serve.py` for local browser review. Keep publishing/tagging/deployment manual and subject to maintainer approval.

The prebuilt WebAssembly codec is included with its C++ bridge and production converter sources. Regeneration uses Emscripten 7.0.5; see web/BUILDING.md. Game bytes are never embedded in the codec.

The authored CRT HTML and committed 240-frame lossless delta pack are in assets/startup. Normal builds need no browser/image tools. Regeneration uses the optional Node/Playwright/Chrome and Python/Pillow tools documented there. The embedded pack adds about 40 MiB of read-only data; temporary playback buffers are released before guest startup.

## Development validation

Native C++ tests cover the unified mapper/prompts, startup decoder, existing shoulder chord handling and profile recovery. tests/jit_selftest_emulated.py executes the production ELF's ARM64 JIT battery using Unicorn (supply `--elf` and `--report`; install Unicorn/Capstone). It does not emulate Horizon, GPU output or full gameplay.

For the corrected integration, `tests/unified_input_tests.cpp` exercises the real
mode/pause/host flags and Xbox analog serializer. `tests/v100_corrections.cpp`
covers guest prompt geometry, completed-work boot quads and guarded title records.
`tests/prompt_raster_audit.cpp` exercises the actual UI atlas/host drawing code with
bilinear sampling; link it with tour_ui.cpp, host_menu.cpp and xmf_texture.cpp and
pass the prepared game root plus its original 620-byte glyph metrics file.
The portable Python test `tests/v100_guest_asset_audit.py --xbe <owned-default.xbe>
--game <prepared-game-root> --out <reports>` executes the original x86 gameplay
predicate in Unicorn and inventories the installed standalone prompt resources.
All save/failure tests must use isolated test directories, never real progress.

The retained harness/ contains the production-runtime Linux/qemu-aarch64 shims and scripted scenarios. Its historical scenario launch scripts contain developer-local paths; adapt those paths to your isolated game/save fixtures. New startup assembly is included by the harness build. No shared WSL, Docker or other project processes were changed for this candidate.

Legacy setup/conversion code and old reports remain as technical references. The active release workflow uses the web installer; do not use old two-layout runtime patchers or Windows packagers for v1.0.0. Existing original source/release checkpoints remain separate rollback references.
