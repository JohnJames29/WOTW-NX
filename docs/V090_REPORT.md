# WOTW-NX v0.90.0 — performance, deko3d and tournaments

v0.81.0 is the baseline. Everything it does — gameplay, physics, characters,
arenas, all five CPU levels (adaptive Extreme/Unfair), native pairing, single
sideways Joy-Cons, shoulder mappings, Switch/PlayStation layouts, Challenge,
music/SFX, profiles and `_SAVES` — runs through the same code paths. v0.90 changes
how the original game code is executed and how its draws reach the GPU, and adds
the tournament formats. **Nothing in this report was measured on a Switch**:
all numbers come from the deterministic qemu harness (below) and are labelled
as such; hardware timings are estimates until the single test.

## 1. What changed

### CPU (JIT)
- **J1 masked fast memory**: guest loads/stores are a masked 28-bit offset from a
  pinned base register (one contiguous 256 MiB guest block plus a 64 KiB pad), with
  a code-range store guard for self-modifying code. No per-access bounds calls.
- **J2 per-flag liveness**: EFLAGS bits are materialized only when a later
  instruction can read them; feature trampolines live in a registered host arena.
- **J3 x87 regions**: the x87 stack stays in ARM registers across stores and
  helper-free integer code; side exits materialize the exact x87 state.
- Inline `REP MOVS/STOS`, chained REP exits, direct block-to-block links with
  per-page unlinking on code writes, JCC/flag fusion, cross-block x87 residency,
  `FILD/FISTP m64`, `FFREE`, `REPE CMPS` fast path, inline fault latch.
- **Call kernels**: the four hottest geometry routines of the game — ray/plane
  (0x6EFE0), point-in-triangle (0x12390+0x122C0), triangle-edge distance
  (0x12210+0x12100) and the downward mesh raycast loop (0x6F070) — run as exact
  host functions at their call sites. A kernel reproduces every register, the x87
  status/tag words, every memory write (including the routine's own stack frame)
  and the retired-instruction count. Anything outside its proven fast path
  (NaN/denormal operands, unusual control word, aliasing, code-window writes)
  returns "not handled" and the original code runs. `kernels=0` disables them.
- If the 32 MiB code cache is refused (seen once in a v0.81 log, 0xD401), 16 MiB and
  then 8 MiB are tried before the slow M1 fallback.

### Graphics: deko3d (default) with GLES rollback
- `source/runtime/gfx/dk_backend.cpp`: device, triple-buffered swapchain, two
  frames in flight with fences, per-frame upload ring, one image pool for textures,
  render targets and the scene, descriptor sets, present pass with bilinear
  scaling; output follows the console mode (1920×1080 docked, 1280×720 handheld)
  and is rebuilt on dock/undock.
- `dk_hle.inc` submits the *same* draws v0.81 produced (same early-outs, texture
  choices, blend/depth/clamp decisions), but vertex work moves to the GPU:
  skinning, two-light character lighting with the original 8-bit quantization,
  particles and the world transform run in `mesh_vsh.glsl`. Native strips/fans
  replace CPU triangulation where the GPU has the topology.
- Texture trust epoch: unchanged guest data is no longer re-hashed every frame.
- The v0.81 GLES2 renderer is still in the binary: `renderer=gl` in `wotw.ini`,
  or hold **ZL** while the game starts. If deko3d cannot initialize, the game
  falls back to GLES automatically.

### Tournaments
Elimination (4/8, bracket) and Points League (3–6, round robin) on top of
original Quick Game matches; 1–4 humans, five CPU levels, arena modes, CPU match
watch/simulate, per-profile save/resume, title counts. See
[TOURNAMENT090.md](TOURNAMENT090.md). The original first-to tournament is kept.

### Other
- Audio mixing runs on its own thread.
- Memory diagnostics now include GPU pool/texture/ring use and host heap use.
- `migrate_install.py` applies the v0.90 settings to a preserved `wotw.ini`
  (old file kept as `wotw.ini.pre-v090`).

## 2. Performance (harness)

All figures are ARM64 instructions executed per frame on the game's main thread
in the deterministic qemu-aarch64 harness (`harness/`), averaged over the same 600
fighting frames (3500–4100) of two 4-player Quick Game replays (1 scripted human,
3 CPU): **Snow Fight (Ice)** and **Desert**. The guest computation is identical in
both builds (same frame-by-frame draw streams), so the counts compare the same
work. Profiles: `harness/analysis/attribute.py` over the plugin's symbol counts.

| millions of instructions / frame | Ice v0.81 | Ice v0.90 | Desert v0.81 | Desert v0.90 |
|---|---:|---:|---:|---:|
| Guest code (JIT output) | 26.36 | 6.99 | 31.59 | 4.95 |
| Call kernels (host versions of guest routines) | – | 1.26 | – | 2.84 |
| JIT runtime helpers (x87 batches, escapes, softfloat) | 5.67 | 0.32 | 5.14 | 0.19 |
| Renderer/platform CPU work (vertex prep, hashing, HLE D3D) | 10.04 | 1.81 | 7.38 | 0.94 |
| C/C++ runtime (memcpy, malloc, locks) ¹ | 0.54 | 1.22 | 0.35 | 0.51 |
| Audio mixing ² | 0.22 | 0.22 | 0.20 | 0.20 |
| **Main thread on Switch** (excl. harness-only) | **42.8** | **11.6** | **44.7** | **9.4** |
| Harness-only (software GPU, shims, virtual clock) | 0.22 | 4.65 | 3.18 | 2.41 |
| p50 / p95 / max of the whole-frame total | 43.6 / 49.9 / 54.2 | 16.7 / 18.5 / 22.4 | 47.4 / 54.8 / 62.6 | 12.0 / 13.7 / 19.6 |

¹ v0.90 includes the harness deko3d shim's own container use (upper bound).
² v0.81 mixes on the main thread; v0.90 mixes on its own thread on the Switch, so
the v0.90 main-thread rows exclude it. v0.81's GLES driver work (Mesa/nouveau)
is not modelled by the harness (stubs), so v0.81 is *under*-counted.

**Main-thread work: about 3.7× (Ice) and 4.7× (Desert) less than v0.81.**
Progression on Ice (whole-frame total incl. harness costs): 43.0M (v0.81) → J1+J2
34.3M → J3 28.8M → deko3d, JIT refinements and the first two kernels 17.9M → all
four kernels 16.5M.

### What this means on a Switch (estimate, not a measurement)

The only hardware data is the v0.81 log: at the 1785 MHz boost clock its heaviest
Challenge window took 21.0 ms per frame (JIT 10.2 ms, vertex prep 3.2 ms, texture
hashing 1.3 ms, GL 4.0 ms, audio 1.4 ms), and 4-player Ice/Desert matches were
reported smooth at that clock. With 43–48M instructions per 4-player frame in the
harness, that corresponds to roughly 1.0–1.5 instructions per cycle on the A57.
**Assuming** the same range, the v0.90 main thread at the **stock 1020 MHz** clock
needs about **6–9 ms (Desert) and 8–12 ms (Ice)** per 4-player frame, plus deko3d
command recording (estimated ≈0.2 ms for ~330 draws), against a 16.7 ms budget.
v0.81 would need ~28–44 ms at 1020 MHz, which is why it relied on the boost clock.

Uncertainties: real IPC of the generated code; memory-system effects the harness
does not model; scenes heavier than these two replays (Challenge stages, more
particles); GPU time at native 1080p/720p is **not measured** (the content is light
for the Tegra X1, but deko3d has never run on a Switch here). The phase timing
lines in the hardware log (`[exclusive]`, `[thread-time]`, `[frame-distribution]`,
`[clocks]`) will give the real numbers.

## 3. Validation

All runs use the final source on the harness build of the same tree. "Frame
identical" means every frame's complete draw stream (geometry, state, textures,
uniforms) hashes equal.

| Check | Result |
|---|---|
| Ice 4P, deko3d, kernels on (5,104 frames) vs reference stream | identical, 0 frames differ |
| Desert 4P, deko3d, kernels on (4,974) / kernels off | identical / identical |
| Ice 4P with the JIT cache forced to the 16 MiB retry path | identical (5 cache flushes) |
| GLES rollback (`renderer=gl`), Ice 4P vs **v0.81** stream | identical, 0 of 5,104 differ |
| All 11 selectable arenas, 4 fighters, kernels on vs off (3.6–4.2k frames each) | all identical; all render correctly |
| Kernel differential self-test, 300k random calls vs original code | 0 mismatches |
| **Real deko3d library** (devkitPro deko3d 0.5.0 *debug* build, all parameter/state checks on) linked into the harness in place of the software GPU: Ice and Desert 4P (1.7M draws, 12k queue submissions), dock/undock ×5 at scale 100 and at scale 50, two tournaments, a Challenge stage, a quick game to its result screen, plus a backend self-test of textures (mipmapped/NPOT/re-upload) and render targets (create/clear/draw/sample/destroy) under every blend/depth/clamp state | **0 deko3d errors or warnings** |
| Dock/undock at `render_scale=100`, 5 switches incl. 1-frame toggles | 1920×1080 ⇄ 1280×720 rebuilt each time, no errors (one black frame per switch) |
| Tournaments: Elimination 4 (CPU champion; P1 champion), Points League (P2 champion), Elimination 8 with watched CPU matches + abandon, quit before result → match replayable, save & exit → restart → resume → match launch, original tournament, Elimination on GLES | all complete as expected |
| Challenge long session 1: 93k frames (~26 min) — 5 stages, then menus | clean exit, 0 allocation failures |
| Challenge long session 2: 95k frames (~26 min) — 10 stages (5 arenas twice) + menus | clean exit; guest pools back to the same main-menu figures (17,850,368 B contig), 0 allocation failures; GPU textures bounded by the 1,024-entry cache (pool ≤ 65 of 224 MiB); host heap +50 MiB then flat (64 MiB asset cache filling); music re-armed every round, 0 audio failures |
| Unit/host tests: tournament logic (ASan/UBSan), feature bridge on the real XBE image, adaptive and expert AI policies, shoulder mapping, profile store, allocator/VM endurance, frame ledger/histogram, geometry index, index packets, texture memo | all pass |
| `migrate_install.py` v0.90 path (both layouts, legacy/fixed folders, failure injection, settings update) | see `validation/v090-migration.json` |

Not covered by the harness: what the Maxwell GPU actually draws (the real-library
build drops the command lists; the picture checks come from the software GPU),
real controllers and pairing UI, sleep/wake, SD timing, the separate audio thread's
scheduling, and the game's own render-to-texture use (no scenario reached it; the
backend's render-target path itself is covered by the self-test above).

## 4. Known limits and risks for the hardware test

- **deko3d has not run on a real GPU.** Rendering results come from the harness's
  reference software GPU (C++ ports of the shaders); separately, the real deko3d
  library in its debug configuration accepted every call of full gameplay runs
  without a single error. The shaders are compiled by devkitPro's `uam` from the
  shipped GLSL. A failed initialization falls back to GLES automatically; a GPU
  fault during play would not — use ZL/`renderer=gl`.
- **Render-to-texture** as the game uses it (`H_RttBegin`) was not reached by any
  scenario; if an effect looks wrong only with deko3d, this is the first suspect.
- **Frame rate at stock clocks is an estimate** (section 2).
- The harness's emulated controller showed the game's "reconnect controller"
  prompt after a dock switch; this is v0.81 controller behaviour, but worth a look.
- The Windows `Setup-WOTW.exe` was not rebuilt (no MinGW toolchain here); use the
  v0.81 setup for asset preparation and replace the NRO and `wotw.ini`.

## 5. Rollback

- Per launch: hold **ZL** → GLES renderer. Per setting: `renderer=gl`, `kernels=0`.
- Whole build: `wotw_nx_v081.nro` (keep it next to the new NRO) or the unchanged
  v0.81.0 release folder. Saves/profiles are format-compatible both ways; v0.81
  ignores `tournament.dat` and the new INI keys.
- Source: git tag `v0.81.0-baseline` (commit `ac8463f`) and `v0.90.0-rc` in the
  repository; `docs/` and `RELEASE_NOTES.md` list every change.
