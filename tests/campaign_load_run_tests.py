"""Differential ordered-load tests and real executable instruction-run replay.

Runs are harvested from the owned executable, not distributed as copied code.
This is production translation on controlled CPU/memory states, not gameplay.
"""
import argparse
import hashlib
import json
import random
import struct
from pathlib import Path
from capstone import Cs, CS_ARCH_X86, CS_MODE_32, CS_OP_REG, CS_OP_MEM
from capstone.x86_const import X86_REG_EAX, X86_REG_ECX, X86_REG_EDX, X86_REG_EBX
from capstone.x86_const import X86_REG_ESP, X86_REG_EBP, X86_REG_ESI, X86_REG_EDI
from polish_cpu_tests import Runner

REGS = [X86_REG_EAX, X86_REG_ECX, X86_REG_EDX, X86_REG_EBX,
        X86_REG_ESP, X86_REG_EBP, X86_REG_ESI, X86_REG_EDI]


def retail_runs(path):
    b = Path(path).read_bytes()
    u = lambda at: struct.unpack_from('<I', b, at)[0]
    base = u(0x104)
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    md.detail = True
    md.skipdata = True
    result, pending = [], []
    key = None

    def flush():
        nonlocal key
        if len(pending) > 1:
            result.append(list(pending))
        pending.clear()
        key = None

    for j in range(u(0x11c)):
        at = u(0x120) - base + j * 56
        _, va, _, off, size = struct.unpack_from('<5I', b, at)
        if b[u(at + 20) - base:].split(b'\0')[0] != b'.text':
            continue
        for ins in md.disasm(b[off:off + size], va):
            ok = (ins.mnemonic == 'mov' and len(ins.operands) == 2 and
                  ins.operands[0].type == CS_OP_REG and ins.operands[1].type == CS_OP_MEM and
                  ins.operands[0].size == 4 and ins.bytes[0] == 0x8b)
            if ok:
                m, dst = ins.operands[1].mem, ins.operands[0].reg
                k = (m.segment, m.base, m.index, m.scale)
                ok = m.segment == 0 and (m.base or m.index) and dst not in (m.base, m.index)
                if ok:
                    if key != k:
                        flush()
                    key = k
                    pending.append(ins)
                    continue
            flush()
        flush()
    return result


def mov_load(dst, base, disp, index=None, scale=0, prefix=b''):
    # Always encode disp32 so negative/wrap/large-displacement paths are explicit.
    if index is not None or base == 4:
        sib = (scale << 6) | ((index if index is not None else 4) << 3) | base
        return prefix + bytes([0x8b, 0x84 | (dst << 3), sib]) + struct.pack('<I', disp & 0xffffffff)
    return prefix + bytes([0x8b, 0x80 | (dst << 3) | base]) + struct.pack('<I', disp & 0xffffffff)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ['baseline', 'candidate', 'xbe', 'report']:
        p.add_argument('--' + name, type=Path, required=True)
    a = p.parse_args()
    old, new = Runner(a.baseline), Runner(a.candidate)
    cases, digest, rows = 0, hashlib.sha256(), []

    def code(body):
        old.code(body, jump_stop=True)
        new.code(body, jump_stop=True)

    def compare(**kw):
        nonlocal cases
        x, y = old.execute(**kw), new.execute(**kw)
        assert x[0] == y[0], (cases, kw, x[0].hex(), y[0].hex())
        cases += 1
        digest.update(y[0])
        return x[1], y[1]

    # Ordered partial success/failure, aliases, RAM ends, wrap, dependency barriers,
    # repeated destinations, displacements out of order, and exact stop budgets.
    specs = [(0, [0, 4], [1, 2]), (6, [-8, -4, 0, 4], [0, 1, 2, 7]),
             (4, [16, 0, 4, 8, 12], [2, 7, 1, 3, 5]),
             (5, [0, 0, 4, 4], [0, 0, 2, 2]), (6, [4, 0, 8], [0, 1, 2]),
             (6, [0, 2], [0, 1]), (6, [0, 8192], [0, 1]),
             (6, [0x7ffffffc, -0x80000000], [0, 1]),
             (6, [0, 4, 8], [6, 0, 1])]
    edges = [0, 0xffff, 0x10000, 0x10001, 0x30000, 0x20fff0, 0x20fff8,
             0x20fffc, 0x20fffd, 0x20ffff, 0x210000, 0x80030000,
             0xffffffff, 0x7fffffff]
    for base, disps, dests in specs:
        code(b''.join(mov_load(d, base, v) for d, v in zip(dests, disps)))
        for address in edges:
            for seed in [1, 3, 19]:
                compare(gprs={base: address}, seed=seed)
        for budget in range(1, len(disps) + 3):
            compare(gprs={base: 0x30000}, budget=budget)
    for base in range(8):
        for index in [None] + [x for x in range(8) if x != 4 and x != base]:
            for scale in ([0, 1, 2, 3] if index is not None else [0]):
                dests = [d for d in range(8) if d not in (base, index)][:3]
                code(b''.join(mov_load(d, base, off, index, scale) for d, off in zip(dests, [-4, 0, 4])))
                for seed in range(3):
                    regs = {base: 0x30020}
                    if index is not None:
                        regs[index] = seed + 1
                    compare(gprs=regs, seed=seed)
    # FS/narrow operations remain on their original path; intervening flag writes,
    # loads into the address register and non-MOV work end a sharing group.
    for prefix in [b'\x64', b'\x66', b'']:
        code(mov_load(0, 6, 0, prefix=prefix) + mov_load(1, 6, 4, prefix=prefix))
        compare(gprs={6: 0x30000})
    code(mov_load(0, 6, 0) + b'\x83\xc6\x04' + mov_load(1, 6, 4))
    compare(gprs={6: 0x30000})

    for run in retail_runs(a.xbe):
        body = b''.join(bytes(i.bytes) for i in run)
        code(body)
        m = run[0].operands[1].mem
        base = REGS.index(m.base) if m.base else None
        index = REGS.index(m.index) if m.index else None
        disps = [i.operands[1].mem.disp for i in run]
        low = min(disps)
        regs = {}
        if base is not None:
            regs[base] = (0x30040 - low) & 0xffffffff
        if index is not None:
            regs[index] = 0 if base is not None else ((0x30040 - low) // m.scale) & 0xffffffff
        compare(gprs=regs)  # cold compile excluded from warm instruction counts
        x, y = compare(gprs=regs, count=True)
        # Exercise exact instruction retirement and real displacement/fault shapes.
        for budget in [1, len(run), len(run) + 1]:
            compare(gprs=regs, budget=budget)
        for edge in [0x10000 - 1, 0x20fffc, 0x80030000]:
            edge_regs = dict(regs)
            r = base if base is not None else index
            edge_regs[r] = (edge - low) & 0xffffffff
            compare(gprs=edge_regs)
        rows.append({'entry': hex(run[0].address), 'guest_loads': len(run),
                     'code_sha256': hashlib.sha256(body).hexdigest(),
                     'baseline_arm64_instructions': x, 'candidate_arm64_instructions': y})
    report = {'passed': True, 'cases': cases, 'real_executable_runs': rows,
              'full_cpu_fpu_memory_fault_retirement_fpcr_fpsr_equal': True,
              'result_sha256': digest.hexdigest(),
              'baseline_elf_sha256': hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
              'candidate_elf_sha256': hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
              'switch_performance_measured': False,
              'limits': 'Real owned-XBE MOV sequences replayed on controlled states through production ARM64 JIT. '
                        'No dynamic gameplay frequency, Horizon, GPU, cycle model or match simulation.'}
    a.report.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps({k: v for k, v in report.items() if k != 'real_executable_runs'}))
    print('Real instruction runs:', len(rows), 'ARM64 warm totals:',
          sum(x['baseline_arm64_instructions'] for x in rows),
          sum(x['candidate_arm64_instructions'] for x in rows), flush=True)


if __name__ == '__main__':
    main()
