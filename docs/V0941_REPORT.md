# WOTW-NX v0.94.1 — SaltyNX start-up audio fix

v0.94.1 is v0.94.0 (tag `v0.94.0-rc`) with one start-up fix. **Nothing here was measured
on a Switch**: the evidence is host tests against a model of the kernel and libnx, the
harness (where SaltyNX is absent), object-file comparison and Wine for the setup.

## 1. The failure (two hardware logs, both launches)

```
[saltynx] sm reopen rc=00010801
[saltynx] connected page=1 block=1 reused=… rc=00000000 api=NVN
[clock-boost] enabled=0 service refused result=0000E401; clocks unavailable
[snd] audout init failed 0000E401; timed silent fallback
```

The SaltyNX FPS block was added in **v0.93.0**; `saltynx_overlay.cpp` is byte-identical in
v0.93.0 and v0.94.0, so the defect is as old as the feature. It shows only with SaltyNX
installed, when the process has no session left.

**Cause.** `svcConnectToNamedPort("SaltySD")` failed with 0x10801 (the process's session
limit; the only session is libnx's `sm:`). The v0.93 code then called `smExit()` (closing
`sm:`, libnx's only user), connected to SaltySD (succeeded: the freed slot), and **called
`smInitialize()` immediately — with the SaltySD session still open**. The reconnect needs
the same slot, so it failed with 0x10801 (the logged `sm reopen`). Nothing retried:
`sm:` stayed closed for the rest of the run, and every later `smGetService` (audout,
clkrst/pcv, psm, …) used the closed handle → 0xE401 (kernel "invalid handle"). Audio fell
back to its timed silent mode.

## 2. The fix (`source/runtime/platform/saltynx_overlay.cpp`, `connectOnce`)

| Point | v0.94.1 |
|---|---|
| Order | SaltyNX work done, command 0 sent, our end closed (`serviceClose`) — **then** `sm:` is re-opened. |
| "Fully closed" | The kernel frees a session's slot only when both ends are closed; SaltyNX closes its end after command 0. `smInitialize` is retried every 1 ms for up to 1 s (a failed `smInitialize` leaves libnx's count at 0, so retrying is clean — checked by disassembling libnx.a: `smInitialize` = count++, connect only from 0, cleanup and count-- on failure; `smExit` = count--, close only at 0). |
| libnx count | `sm:` is lent only if this code closed it: after `smExit()` the session must be inactive; if another user kept it open (count > 1), the count is restored with `smInitialize()` (no IPC) and nothing is lent. If `sm:` was not open, nothing is lent. |
| Failure paths | Every path gives `sm:` back exactly once (RAII; session object declared after the loan, so it is closed first): connect fails after lending, page handle fails, map fails, reserve fails. |
| Session capacity | Unchanged strategy (lend `sm:` for a few ms, early on the main thread before any other thread exists); the later once-a-second retry never lends. The session limit is not raised (no `svcSetResourceLimitLimitValue`: it would change the system's application resource limit). |
| Diagnostics | `[saltynx] out of sessions (rc=… sessions=used/limit): lending sm:`, `[saltynx] sm: restored attempts=… waitedUs=… sessions=…` or `[saltynx] ERROR sm: not restored …`. The session count uses the resource-limit SVCs 0x30/0x31 only when hinted (`envIsSyscallHinted`), else "unknown". |
| Unchanged | The FPS block (page handle, reuse of an earlier block, reserve, magic last, per-frame and per-second updates, API = NVN with deko3d / EGL with GLES), `saltynx=0`, the not-installed path. |

**Residual risk (stated, not hidden).** If SaltyNX never closed its end of the session, the
slot would never come back: after 1 s the port logs `ERROR sm: not restored` and continues
(services fail as in v0.94.0). `saltynx=0` in `wotw.ini` avoids contacting SaltyNX at all.

## 3. Verification

**Host tests** (`tests/saltynx_tests.cpp`, model `tests/saltynx_mock/switch.h`, ASan/UBSan,
each scenario in its own process): **16 of 16 pass** — connection with a free session (sm:
untouched), not installed, disabled in wotw.ini, session exhaustion with lend and restore,
SaltyNX closing its end 5 ms late (restore retried 6 times), SaltyNX's port refusing (no
lend), port refusing after the lend (sm: back at once), `sm:` shared (count 2: not lent,
count restored), `sm:` not open (nothing lent), page handle / map / reserve failures,
block reused from an earlier run, resource-limit SVCs unhinted, the once-a-second retry
never lending, and a server that never closes (gives up after 1 s, libnx count consistent).
Each passing case checks: `sm:` active with the same libnx count, a later service request
succeeds, `sm:` was never re-opened while our SaltySD end was open, and the SaltySD slot is
released; the FPS cases check the block (fps 60, API NVN, resolution 1280×720).
**The same model with the v0.94.0 source reproduces the hardware log**: `sm reopen
rc=00010801`, `sm:` lost, a later service request fails with 0xE401.

**Scope.** Switch build 0.94.1 compared object by object with the v0.94.0 build
(`e665132a…`): **76 of 78 objects byte-identical**; `main.o` differs only in the log banner
string (`.rodata.main.str1.8`; every code section identical); `saltynx_overlay.o` is the
fix. Graphics, controls, audio, music streaming, performance and gameplay code are
unchanged. Harness (no SaltyNX there): start-up, a Quick Game fight and a watched team
tournament match give **frame-for-frame identical images** (per-frame hashes) and the same
results as v0.94.0; audio initialises.

**Setup / migration.** Setup-WOTW.exe 0.94.1 rebuilt twice byte-identical; CLI suite and
GUI (both layouts, upgrade of a v0.94.0 folder keeping profiles, saves and wotw.ini, failure
case) under Wine; manual migration 7 cases with v0.94.0 as the previous runtime.

## 4. On hardware (`V0941_HARDWARE_TEST.md`)

Music and sound with SaltyNX installed; Status Monitor still shows the FPS; the log lines
`sm: restored` and `[clocks] … validDomains=7`, and no `audout init failed`.
