# Independent read-only review: AdjacentNativeCondition

Reviewed the active emitter's `AdjacentNativeCondition`, `EmitOp(F_JCC)`,
`EmitAlu`, `FlagsFromNZCV`, `FlagsLogical/Mask/8`, INC/DEC and flag-liveness gates.
No correctness defect was identified in the inspected NZCV borrowing paths.
This is a source review, not a replacement for the fresh corrected-harness tests.

- The optimization requires the immediately preceding guest instruction in the
  same block; index zero declines. Incoming links therefore cannot borrow a
  predecessor's NZCV or the budget/prologue comparison.
- Admitted wide ALU/TEST forms are register-only or EAX-immediate and exclude
  byte/word widths. They cannot enter guest load/store/helper tails after producing
  flags. INC/DEC are likewise direct 32-bit register arithmetic.
- The wide arithmetic producer materializes guest N/Z/V from the same native
  NZCV values. The subsequent CSET, ORR, EOR, UBFX, parity-table load, MOVN and AND
  operations do not set native flags, so the matching N/Z/V survive to JCC.
- Logical OR/XOR finish a CMP of the result with zero; AND/TEST use ANDS. Those
  native operations produce the guest N/Z and V=0 required for logical semantics.
  Wide TEST immediate zero is safe because its ANDS still executes before the
  constant guest-flag specialization. Byte TEST immediate zero has no CMP in
  its specialization and is explicitly excluded from the byte shortcut.
- Byte TEST shortcuts borrow only EQ/NE. Their zero-extended result's native sign
  cannot represent guest bit 7, and signed/overflow conditions correctly decline.
- Native conditions borrow only OF, ZF, SF and SF/OF combinations. Carry and parity
  branches always use the materialized guest representation, avoiding ARM's
  subtraction carry inversion and the independently initialized parity table.
- `previousFlagsOmitted` blocks borrowing a producer for which eager guest flags
  were removed. The carry-only publication optimization is enabled only when the
  following guest instruction is INC/DEC; it is not enabled for an adjacent JCC.
- Profiling is inserted at block entry, not between the adjacent producer and
  consumer. All intervening guest instructions, helpers, memory forms, SSE/x87
  islands and non-admitted producers decline this shortcut.

The final outgoing-edge routines can overwrite native scratch flags only after
the conditional branch has selected its edge. Guest flags remain materialized
for successors, helpers, exits and observers. The review does not revive any old
parity-sensitive replay evidence: tests must run the actual production static-data
constructors and verify all 256 parity entries, as the corrected harness now does.

No runtime was modified and no physical execution-time improvement is claimed.
