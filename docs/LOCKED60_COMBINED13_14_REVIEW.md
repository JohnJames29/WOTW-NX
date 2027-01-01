# Independent combined13/14 source review

Compared `hotspot-combined-private/WOTW-NX/source` with the sealed cycle11 source. Exactly three runtime files differ: `jit_arm64.h`, `jit_emit.cpp`, `jit_x87_inline.inc`. No issue was found in their semantic interaction.

Cycle13 publishes exactly the six arithmetic bits directly; all inserted BFI/value/load instructions preserve NZCV, result and flag scratch registers do not alias, and there is no helper or guest fault edge within publication. INC/DEC preserve CF. The adjacent NZCV branch path retains its original constraints.

Cycle14's materialized flag branches consume those same bits: OF11, CF0, ZF6, SF7, PF2; ORR-with-right-shift6 places CF|ZF in bit0; EOR-with-right-shift4 places SF^OF in bit7; ORR with original flags shifted left1 adds ZF into bit7 for LE/G. Conditional inversion matches the original even/odd x86 condition convention. The TB relocation preserves opcode/register/bit fields, patches imm14 bits18:5 and rejects offsets outside the signed14-bit word range. A rejected long branch remains an emitter failure rather than a silently wrapped target.

The x87 TB tests consume status-register w6 bit5 exactly where the old UBFX/CBNZ pair tested PE. Both forms preserve NZCV. Omitting their scratch-register writes does not create a new dependency: the skipped and fallthrough paths define subsequent flag scratch before use. No FPU result, sticky status or rounding behavior changes in this substitution.

This review complements production differential and encoder execution tests; it does not establish Switch timing or a full-game compatibility claim.
