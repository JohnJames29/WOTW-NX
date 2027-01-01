# Rebuild and validation

This is complete public homebrew source. The generated original-game translation
and its private manifest are regenerated from your own Xbox executable. Xbox game
assets, the executable and private fixtures are not in the source archive.

The tested environment used devkitA64 GCC15.2, libnx4.12, the Switch GLES2/Mesa
port libraries, Python3.12, Unicorn2.1.4 and Capstone5.0.6. Exact versions and
hashes for the delivered build are recorded in the validation reports.

1. Extract `WOTW-NX-v0.80.0-source.zip`. Keep the `WOTW-NX` folder structure.
2. Generate the locally owned translation:

   `python tools/prepare_native.py --xbe "path/to/original/default.xbe"`

3. Build with devkitPro/portlibs installed:

   `python tools/build_switch_native.py --portlibs "C:/devkitPro/portlibs/switch" --out build --style switch --version 0.80.0`

   The normal Makefile is also provided. The output is
   `WOTW-NX-v0.80.0.nro`; NACP and startup diagnostics identify version 0.80.0.
4. Install the Python validation dependencies in `requirements-dev.txt` and run:

   `python tools/validate_campaign_cpu.py --baseline "path/to/r27.elf" --candidate build/WOTW-NX-v0.80.0.elf --xbe "path/to/original/default.xbe" --out validation/cpu --jobs 2`

   `python tools/validate_locked60_extensions.py --baseline "path/to/r27.elf" --candidate build/WOTW-NX-v0.80.0.elf --xbe "path/to/original/default.xbe" --out validation/extensions --jobs 2`

   These execute24 production suites and23 targeted suites. The new rollback ZIP preserves r28. Historical r27 source is available in
   earlier releases for reproducing the r27 numerical reference.
   The FI16 repair's dedicated test deliberately uses r27's original helpers as
   authority where its old direct native path is wrong.
5. `tools/validate_locked60_resources.py` checks static code capacity with profiling
   off/on and compiled deferred logging. `tests/source_rebuild_tests.py` compares
   clean source builds while allowing only GNU build-ID metadata differences.
   Emulation results and instruction counts do not establish physical Switch FPS.

For Windows setup, `tools/register_runtime.py` records the four reviewed face-
button instructions and both program hashes. Rebuilding a different NRO requires
reviewing/registering its offsets, not guessing them from an earlier release.
`tests/candidate_controls_tests.py` executes the complete compiled input hook for
both layouts, four slots and all65536 masks per slot, with OS polling stubbed.
`tests/candidate_install_tests.py` exercises Python and native Windows conversion,
legacy backups, preserved settings/saves, reversible styles and corrupt-runtime
rejection. `tools/build_windows_setup.py` creates the standalone EXE from those
registered profiles and the supplied homebrew runtime.

Source exports exclude owned generated code, raw assets, private validation logs,
build products and caches. The release's validation folder contains bound evidence
and limitations; the engineering journal preserves rejected approaches and test
corrections. Historical r25/r26/r27 packaging tools remain for provenance; the
current release tool is `tools/package_release080.py`.
