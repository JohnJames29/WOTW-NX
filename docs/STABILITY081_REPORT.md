# Memory stability foundation (retained)

This builds on the expert-combat candidate the user tested successfully. Adaptive
combat, learned-data formats, native pairing, controller layouts, original
Challenge rules and profile formats are preserved. This is an experimental
stability candidate, not a claim of complete crash immunity or new Switch FPS.

## Allocation failure: what is established

The complete new log terminates at swap 78,829 after a 9,613,056-byte contiguous
request fails, an original `DbgBreakPoint` occurs and the resource reader copies
through zero at `00016957`. The buffer exactly matches the graphics payload size
at offset 0x2C of the owned `GFX/FE/LEVEL.xmf`. The nearby DSSTDFX messages are
not evidence that this allocation is audio: that sound bank is only 24,936 bytes.

The original path is XMF parser `79EE0`, GPU dispatch `7C4D0`, allocation registry
`8BD00`, `95800`/XAPI and `MmAllocateContiguousMemoryEx`. The reader `16940`
performs the failing copy. Its original error path asserts and then continues;
the old host treated the assertion as a no-op, allowing the null copy.

One concrete port defect consumed half the game's 64 MiB contiguous pool:
the bridge's 32 MiB emulated command ring was allocated there before gameplay.
A fallback texture-lock scratch could consume another 8 MiB. Both are now in
the checked, disjoint guest-address gap `04000000..06800000`, inside the existing
backing. The loaded XBE must fit below that region. Ring size, rendering and the
game's 64 MiB pool are unchanged; guest backing is not enlarged.

This establishes incorrect capacity accounting, not a uniquely proven physical
leak. The captured log lacks allocation owners, live bytes and free-span data.
Its constant process-memory reading reports a large reservation and cannot
distinguish guest capacity pressure from fragmentation or retained resources.
The new ownership diagnostics are needed to establish the real long-session
live set. No arbitrary scene-wide free or increased game-pool size is used.

## Other corrected failure paths

- Allocation metadata is bounded by the pool's maximum page count. Allocation
  and free do not allocate host metadata. Sorted/coalesced free spans, best fit,
  checked alignment/overflow and exact ownership prevent invalid bookkeeping.
  Invalid frees stop at the kernel boundary. Zeroing/reuse/free invalidate stale
  translated code. Bounded owner/epoch records expose retained allocations.
- `NtFreeVirtualMemory` previously freed an entire reservation for
  `MEM_DECOMMIT`. The corrected implementation keeps the reservation, tracks
  committed pages, preserves already-committed contents, validates release and
  rolls back failed new commitments. It remains an emulated memory service,
  not a complete Xbox MMU/page-protection implementation.
- A failed allocation still returns null according to its API. If the original
  game asserts about that failure in the same frame, execution stops before
  continuing its invalid resource copy. No missing asset is silently accepted.
- Missing fault checks before kernel/KPCR bulk initialization and HMAC reads are
  fixed. Pointer-to-guest conversion avoids comparisons between unrelated C++
  objects. Texture locks validate mip and full-span bounds; valid large backing
  remains supported. A truncated row pitch is rejected before copying rows.
- Application shutdown no longer commits a save transaction left open between
  multiple guest writes. Only the game's explicit successful close commits;
  incomplete or failed transactions are discarded with previous progress kept.
- Static analysis also found copy/verification loops that could read again
  after partial I/O errors. They now stop on error/EOF before another read and
  report verification failure. Original profile/save formats remain unchanged.

## Memory measurements and endurance scope

| Check | Before / after evidence |
|---|---|
| Bridge command ring charged to game pool | 32 MiB / 0 MiB |
| Game contiguous pool capacity | 64 MiB / 64 MiB |
| Available before game allocations, after bridge setup | 32 MiB / 64 MiB; a used old fallback could reduce the former to 24 MiB |
| Guest backing reservation | 268,369,920 bytes / unchanged |
| New bounded allocator/VM metadata | About 1.01 MiB total; replaces small, dynamically growing metadata |
| Original XMF load/collector replay | 24 cycles, 48 FE/arena phases, 291 resource loads; zero allocated bytes and one 64 MiB free span after every phase |
| Original CRT heap through production ARM64 | 24 cycles in each execution tier, 144 allocate/free pairs per tier; reservation returns to 1 MiB every cycle |
| Native allocator stress | 16,384-page census, 100,000 mixed operations, 100 allocator and 100 virtual-memory cycles |
| Profile/model persistence fixture | 80 boundaries across four profiles, 80 reloads, four forced write failures; progression fixtures unchanged |

The real-resource replay executes original `79EE0` parsing and `8BD60` cleanup
with the production allocator. It covers 57 resources; 96 XBD operations cover
their geometry prefixes, not full character animation loading. A deliberate
24 MiB live-allocation fixture plus the old 32 MiB bridge charge reproduces the
exact original `16957` null write. The same asset loads after isolating scratch.
That 24 MiB fixture is controlled pressure, not an invented hardware trace.

The production M2/M1 checks exercise actual compiled kernel allocation, VM,
failure-stop, lock, HMAC, texture-pitch and save-close/shutdown paths. File/OS
boundaries are controlled; native atomic filesystem tests separately use real
isolated files. No user save directories are modified during testing.

Candidate-bound JSON results accompany delivery. They identify sanitizer,
static-analysis, original-code, CPU/JIT, profile/controller, installer and package
checks separately. Resource replay and model fixtures do not constitute complete
Tom/Jerry Challenge simulation, physical endurance or hardware performance.

## Earlier completion fault and audit limits

The earlier `1D477` read was reproduced with a stale Tournament flag selecting
an incomplete front-end factory. The existing targeted Challenge-entry reset
is retained unchanged. The new hardware session runs that hook twice, including
clearing a stale flag on the second entry, completes Tom according to the user
and records no recurrence of `1D477`. Other completion routes still require
acceptance; neither crash is hidden with a null-read workaround.

The audit traced the original GPU registry and collector, guest heaps, execution
reuse, file transactions, host graphics caches, audio ownership and profile/AI
lifetime. Original registered XMF allocations are reclaimed in replay, so no
unproven missing-free patch is installed. Existing texture cache (96 MiB), render
targets (64 MiB/16 slots), asset cache and audio object/packet limits are retained.
No newly confirmed audio/graphics leak is established by the supplied log.
Their full physical lifetimes, suspend/resume and driver behavior remain outside
the automated resource replay. No speculative JIT/renderer rewrite is included.

The important remaining acceptance is a long physical session across Tom and
Jerry, other stages, saves/reloads and controller lifecycle. Use the single
combined checklist. Retain the supplied tested expert rollback of the same layout.

The current candidate adds the audio/shoulder corrections documented in
`AUDIOINPUT081_REPORT.md`; use `AUDIOINPUT081_HARDWARE_TEST.md` for the single
combined acceptance session. The measurements above describe this foundation.
