# Build and validate r26

Use devkitA64 GCC 15.2.0, libnx 4.12.0, Switch Mesa 20.1.0-5 and libdrm_nouveau 1.0.1-2,
with the same O3/Cortex-A57 flags/link order as r25. No unsafe fast-math is added.

~~~
python -m pip install -r requirements-dev.txt
python tools/prepare_native.py --xbe /path/to/owned/default.xbe
python tools/build_switch_native.py --portlibs C:/devkitPro/portlibs/switch --out build-r26
~~~

This regenerates private game-derived regions locally; they are intentionally
excluded from public source. All 73 translation units are rebuilt. A configured
devkitPro/MSYS setup can also use make. Set TEMP/TMP to a writable directory
where necessary. See SUPPORTED_FILES.md for the supported owned XBE hash.

Use the preserved r25 ELF/source for comparison. Core commands:

~~~
python tests/polish_cpu_tests.py --suite sse --baseline r25.elf --candidate build-r26/wotw_switch_full_r16.elf --xbe /path/to/owned/default.xbe --report validation/polish_sse_tests.json
python tests/polish_cpu_tests.py --suite memory --baseline r25.elf --candidate build-r26/wotw_switch_full_r16.elf --xbe /path/to/owned/default.xbe --report validation/polish_memory_tests.json
python tests/polish_integer_tests.py --baseline r25.elf --candidate build-r26/wotw_switch_full_r16.elf --report validation/polish_integer_tests.json
python tests/polish_fault_tests.py --baseline r25.elf --candidate build-r26/wotw_switch_full_r16.elf --report validation/polish_fault_tests.json
python tests/polish_fp_bridge_tests.py --baseline r25.elf --candidate build-r26/wotw_switch_full_r16.elf --report validation/polish_fp_bridge_tests.json
python tests/polish_fp_status_tests.py --baseline r25.elf --candidate build-r26/wotw_switch_full_r16.elf --report validation/polish_fp_status_tests.json
python tests/jit_selftest_emulated.py --elf build-r26/wotw_switch_full_r16.elf --report validation/polish_jit_selftest.json
python tests/maximum_jit_capacity_tests.py --baseline r25.elf --candidate build-r26/wotw_switch_full_r16.elf --xbe /path/to/owned/default.xbe --report validation/polish_capacity_tests.json
python tests/polish_geometry_replay.py --baseline-root /path/to/r25-source --assets /path/to/owned/prepared-game --compiler /path/to/g++.exe --out geometry-check --devkitpro C:/devkitPro --all-arenas
python tools/audit_r26_source.py --baseline /path/to/r25-source --geometry-source geometry-check/polish_geometry_replay.cpp
~~~

Run the retained maximum_fp_edge_tests, maximum_fp_retail_math_tests,
maximum_fp_workloads, maximum_fp_fucompp_tests, maximum_fp_emitter_limits,
maximum_jit_tests, maximum_jit_mixed_tests, fp_counter_regression_tests and
maximum_audio_arm64_tests against the same ELF. Each has --help and report output.
These execute real compiled/emitted ARM64 in Unicorn with OS boundaries stubbed;
counts are not cycles or FPS. Pressure labels in older tests are loop lengths,
not multiplayer simulation.

Host tests (MinGW-w64 compiler runtime DLLs on PATH):

~~~
g++ -O3 -std=c++17 -I source tests/polish_index_packet_tests.cpp -o index-packets.exe
g++ -O3 -std=c++17 -I source tests/polish_texture_memo_tests.cpp -o texture-memo.exe
index-packets.exe
texture-memo.exe
python tests/polish_pushbuffer_tests.py --replay-source geometry-check/polish_geometry_replay.cpp --fixture geometry-check/owned-geometry-fixtures.bin --compiler /path/to/g++.exe --out pb-check --report validation/polish_pushbuffer_tests.json
~~~

tools/run_sanitizer_check.py accepts --compiler --source --out --report,
--include source, optional --argument fixture and repeated --track header paths.
It builds with AddressSanitizer+UBSan and halts on errors. Geometry-generated
fixture bytes and replay executables remain private development artifacts.
The replay source automatically includes each baseline's own geometry helpers.

Controller offsets must be reviewed after rebuilding. These apply only to the
delivered candidate:

~~~
python tools/register_runtime.py --runtime build-r26/wotw_switch_full_r16.nro --name r26-final-performance-polish --face-offsets 0x1b10c 0x1b110 0x1b124 0x1b134
python tests/candidate_controls_tests.py --switch-elf build-r26/wotw_switch_full_r16.elf --ps2-elf build-r26/wotw_switch_full_r16.elf --report validation/polish_controls_tests.json
python tests/ram_log_regression_tests.py --working-nro /path/to/original-r20-or-r23.nro --baseline-elf r25.elf --failed-elf /path/to/r22.elf --corrected-elf build-r26/wotw_switch_full_r16.elf --report validation/polish_ram_log_tests.json
g++ -std=c++17 -O2 tests/setup_host_driver.cpp tools/windows_setup/patch_core.cpp -lbcrypt -o setup_host_driver.exe
python tests/candidate_install_tests.py --runtime runtime/retained-runtime.nro --legacy /path/to/r25.nro --xbe /path/to/owned/default.xbe --font /path/to/owned/FONT.xmf --driver setup_host_driver.exe --out install-r25
~~~

Repeat upgrade checks with retained r20/r23/r24 NROs and save each report.
The original NRO activation probe uses reviewed r20/r23 instruction offsets;
--baseline-elf exercises r25 using symbols. Do not pass r25 to --working-nro.

tools/analyze_r25_log.py records every physical timing window and explains its
inferred grouping. The original log remains private; only relative game resource
paths and measurements enter the public report.

Use tools/package_r26_release.py --mode source for a clean public export, then
--mode release after all named gates/rebuild checks pass. The latter requires
the protected r25 folder, final ELF/NRO and an empty output folder. It includes
one recommended NRO and a separately labeled r25 rollback archive. Older
packagers/tests refer to their named historical releases.
