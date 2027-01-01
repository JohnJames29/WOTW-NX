# Original call paths behind the reported dispatcher buckets

Read-only analysis of the owned Xbox executable, SHA-256
`af24eb1094ea69e66ae256d3da5f53f314109533f5f117e764311afb5970d7c9`.
Platform API names below come from the actual active bridge table in
`source/main.cpp::installHeadlessPlatformBridge`, not guessed SDK addresses.
The complete profiled hardware capture remains the source of observations;
these static paths explain possible execution relationships, not callee counts
or per-function execution time. No runtime or release was modified.

The dispatcher reports `EIP & ~63`. Several bucket starts are **not instruction
boundaries**. The addresses in the first column therefore denote regions, not
entry points or the exact sampled instruction. Function ranges below are
end-exclusive reachable-code envelopes from direct-call/previously verified
entries, without recovered debug symbols. Shared tails are identified separately.

| Dispatcher bucket | Containing entry and reachable range | First recovered instruction start inside bucket | Verified behavior / relation |
|---|---|---|---|
| 82740–8277F | 82700–827E6 | 82740 | Four-stage resource/state loop; palette and texture bindings through known bridge hooks. |
| 12C40–12C7F | 12920–1324F | 12C43 | Geometric calculations; calls triangle/plane predicates and grouped-record geometric queries. |
| 7DA80–7DABF | 7D9D0–7DAFB | 7DA80 | Enumerates 0x54-byte stream records, computes format stride, obtains/copies a data view and prepares attribute pointers. Called by the indexed coordinate updater 86220. |
| 390C0–390FF | 38EF0–3910B | 390C4 | Object-state/transform routine; copies a 64-byte matrix and calls basis construction and matrix/vector transformation. Exact character/animation ownership is unresolved. |
| 43B40–43B7F | 42900–43E32 | 43B42 | Part of a much larger object routine. Repeated calls to 6F220 lead directly to the same geometric-query family as 12920. |
| 838C0–838FF | 83860–8398D | 838C1 | Graphics submission wrapper: shader constants, texture binding, shader selection and pushbuffer submission. |
| 84FC0–84FFF | Entry 84FD0, primary body through 85174; shared tail/state dispatcher at 84D00–84F94 | 84FD0 | Frame-buffer/state rotation, RDTSC bookkeeping, known Swap hook and queued graphics-state dispatch. |

First recovered instruction start does not identify which instruction was sampled
inside a bucket. Every reachable start inside each bucket is retained privately
in `dispatch-static-callpaths.json`. The calls-only export prepared by root omits
raw instruction dumps.

## 82740: verified palette/texture state work

The containing routine 82700 iterates four stages (`edi` increments from zero;
the count starts at four), comparing an incoming resource pointer with cached
stage state. When the resource changes:

- **82744 → 98140**, explicitly registered as `D3DDevice_SetPalette` / `H_SetPalette`.
- **8274E → 97F90**, registered as `D3DDevice_SetTexture` / `H_SetTexture`.
- The no-resource/default branch also calls **827B5 → 97F90**.

The format/state selector at 82768 uses a four-entry bounded jump table at 827E8;
the preceding unsigned comparison limits its index to 0..3. Resolving those four
targets recovers valid instruction boundaries in the upper portion of this bucket.
This is verified graphics-state behavior. There is no direct edge from this
routine to the requested geometric or coordinate-update families. Its dispatcher
wall time can still span later work in a chained execution context.

## 12C40: a direct bridge to the measured geometric family

12C43 prepares arguments, and **12C49 → 12390** invokes the triangle point-test
family already examined from original code. Its branches call **124B0 → 122C0**
and **12500 → 122C0**, the vector/edge predicate with original floating-point
comparison behavior. The same enclosing 12920 routine also calls:

```
12920 --1309B--> 6F070
6F070 --6F11F--> 6EFE0
6F070 --6F142--> 12390 --> 122C0
```

6EFE0 calculates a plane/vector intersection parameter; 6F070 traverses grouped
0x44-byte records and retains an accepted candidate using that parameter and the
triangle predicate. The floating-point and comparison semantics support these
mathematical descriptions. Labels such as player collision, AI, combat or camera
query are not established by addresses alone.

This relationship explains why exact hot PCs in **12920, 12390/122C0 and
6F070/6EFE0** can occur within the same larger game-side calculation family.
Static calls do not prove every branch or descendant ran in each sampled chain.

## 43B40: another caller of the same geometric queries

The bucket lies inside the large 42900 routine. Calls at **43B47** and **43B76**
target **6F220**; neighboring calls at **43B0E, 43BA5 and 43BD4** do likewise.
6F220 prepares pointers from its argument record plus a global context and calls
**6F249 → 6F070**, then stores the returned boolean at record+0x80. Thus:

```
42900 --> 6F220 --> 6F070 --> 6EFE0
                          --> 12390 --> 122C0
```

This is a verified repeated geometric-query path. The surrounding routine also
normalizes vectors and transforms coordinates, but its exact gameplay class/name
is unresolved. Calling the whole routine physics or combat would exceed the
evidence. These geometric descendants are separate from the graphics API hooks.

## 7DA80 and the 86220 indexed-coordinate updater

The entry 7D9D0 walks records using a 0x54-byte stride. It calls **7DA0E → 7C270**
to compute a data stride from up to 16 component descriptors (sentinel 0xB), using
the size table at 179CE0. It either copies a region into a provided destination,
or calls **7DA79 → 9A6F0** and adds a computed byte offset to the returned pointer.
Then **7DAA7 → 7D560** prepares pointers for the described attributes.

9A6F0 emits an original graphics command, uses the push-space helper 9CCE0 on
its slow path, and returns resource.data OR 0x80000000. Its exact SDK API name is
not declared by the active hook table, so no unverified SDK name is assigned.
This is sufficient to identify a graphics-buffer/data-view path.

The important relationship is **reverse call direction**:

```
86220 --8624E / 863D2--> 7D9D0   (dispatcher bucket 7DA80)
86220 contains exact hot native block 862ED
```

86220's indexed three-coordinate update is therefore directly coupled to stream
data-view preparation. It is not established that 7D9D0 calls back into 86220.
The original X versus Y/Z intermediate rounding differs in the updater, so a
uniform SIMD interpolation formula is not justified by this relationship.

## 390C0: transform work, with unresolved object ownership

The containing 38EF0 routine reads and updates fields of an object passed in ECX,
using branches selected by its flags. It invokes helpers at 7F240, 7ED70 and
80060, then copies 16 DWORDs from a template at F5790 into stack scratch:

- **390DD → 113A0** constructs a basis using two normalization calls to 11220 and
  a cross-product call to 112B0.
- **390F6 → 112F0** performs the original matrix/vector arithmetic.

These mathematical operations are verified. A direct path from 38EF0 to the six
requested native families was not found in this bounded exploration. Its helpers
include data selection, original numeric conversions and other unclassified work;
additional paths may exist beyond the inspected direct calls. Character pose or
animation ownership remains a hypothesis and is not used as a measured label.

## 838C0 and 84FC0: graphics submission and frame/presentation context

The graphics wrapper 83860 has verified bridge calls:

| Original call site | Destination | Active bridge name |
|---|---|---|
| 838A0 | 99340 | SetVSConst1 |
| 838AF | 993A0 | SetVSConst4 |
| 838F8 | 97F90 | D3DDevice_SetTexture |
| 83928 | 99600 | LoadVertexShader |
| 83938 | 99CC0 | SetPixelShader |
| 83959 | 9A280 | RunPushBuffer |
| 83961 | 99AC0 | SetVertexShaderInput |

Other calls, including 838C1/838D6 → 96050, are original state routines without a
name asserted here. The state dispatcher **84D00** has a bounds-checked 12-entry
jump table; one state calls **84E0F → 83860**. The frame routine 84FD0 calls or
tail-jumps to 84D00, so the buffered draw path is statically reachable from that
frame context.

The **84FC0 bucket begins in data**, not at the frame entry: 84FC0 stores the last
pointer of the 12-entry jump table at 84F94. Relevant executable starts within the
bucket begin at **84FD0**. This explains why decoding bytes starting at the rounded
bucket base would be wrong.

Verified frame path:

```
84FD0 --84FD2--> 809D0     rotate/reset double-buffered state and counters
      --84FEA--> 824B0     copy matrix/state inputs and reset state flags
      --850B0--> 9B1D0    D3DDevice_Swap / H_Swap
      --85109 / 85166 / tail--> 84D00 --> 83860 --> RunPushBuffer and shader hooks
```

84FD0 also reads RDTSC at **8500F** and **850D2**, scales elapsed values with the
game's 3/2200 conversion and updates counters. The original frame/presentation
wrapper is therefore a verified explanation for rare long whole-dispatch
observations. Its wall time can contain rendering, audio, swap/pacing waits and
many later guest blocks; it is not 5.8 ms of arithmetic at address 84FC0.
The physical log's final 69 observations of this bucket remain valid, but cannot
be interpreted as exact per-function CPU cost.

## Limits and engineering consequence

The maps distinguish two related geometric-query callers (12C40/43B40), stream
preparation associated with coordinate updates (7DA80/862ED), transform work
(390C0), graphics state/submission (82740/838C0) and a frame/presentation wrapper
(84FC0). They support replay selection and help prevent a graphics-driver rewrite
being justified by a whole-chain timing bucket alone.

No raw runtime state or exact call trace was captured, no unknown class/function
names were invented, and no per-function time or candidate speedup is claimed.
The original-XBE maps and physical log do not depend on the old ArmElf harness.
Earlier parity-sensitive replay paths/counts are superseded by the corrected
production-constructor/parity-initialized harness and are not reused here.
The 6-ms JIT target remains primary and unverified; no fallback is selected.
