"""Production ARM64 stack/indirect-call differential and forced-helper checks."""
import argparse
import hashlib
import json
import struct
from pathlib import Path
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_X11, UC_ARM64_REG_X30, UC_ARM64_REG_SP
from polish_cpu_tests import Runner


class StackRunner(Runner):
    def __init__(self, path):
        super().__init__(path)
        self.clobbers = 0
        self.pending = set()

        def entry(u, address, size, data):
            ret = u.reg_read(UC_ARM64_REG_X30)
            if ret in self.pending:
                return
            self.pending.add(ret)
            holder = []

            def returned(uc, pc, size, data):
                uc.reg_write(UC_ARM64_REG_X11, 0xdeadbeef)
                self.clobbers += 1
                self.pending.remove(ret)
                uc.hook_del(holder[0])

            holder.append(u.hook_add(UC_HOOK_CODE, returned, begin=ret, end=ret))

        u = self.u
        addr = self.e.symbol('JitStoreSlow')
        u.hook_add(UC_HOOK_CODE, entry, begin=addr, end=addr)
        u.mem_write(self.e.RAM + 0x1000, bytes.fromhex('b8 0dc01c05 c3'))

    def execute(self, force_stack=None, **kw):
        guard = struct.unpack('<Q', self.u.mem_read(self.e.symbol('g_jitGuardE'), 8))[0]
        watched = None
        if force_stack is not None:
            # Conservative watched-store superset forces the real helper path.
            va = ((force_stack - 4) & 0x7fffffff) & 0xffffffff
            if va < 0x10000000:
                watched = guard + (va >> 6)
                prior = bytes(self.u.mem_read(watched, 1))
                self.u.mem_write(watched, b'\x01')
        try:
            out, count = super().execute(**kw)
        finally:
            if watched is not None:
                self.u.mem_write(watched, prior)
        assert self.u.reg_read(UC_ARM64_REG_SP) == self.e.STACK + 0x3ff00
        return out + bytes(self.u.mem_read(self.e.RAM, 0x200000)), count


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ['baseline', 'candidate', 'report']:
        p.add_argument('--' + name, type=Path, required=True)
    a = p.parse_args()
    old, new = StackRunner(a.baseline), StackRunner(a.candidate)
    cases, digest, rows = 0, hashlib.sha256(), []

    def code(body):
        old.code(body, jump_stop=True)
        new.code(body, jump_stop=True)

    def compare(**kw):
        nonlocal cases
        x, y = old.execute(**kw), new.execute(**kw)
        assert x[0] == y[0], (cases, kw, hashlib.sha256(x[0]).hexdigest(), hashlib.sha256(y[0]).hexdigest())
        cases += 1
        digest.update(y[0])
        return x[1], y[1]

    # Consecutive POPs: repeated destinations must not emit an unpredictable
    # duplicate-register LDP. POP ESP terminates a group and keeps its own rule.
    for regs in [[0, 1], [7, 6, 5, 3], [0, 0, 1, 1], [3] * 8,
                 [0, 1, 2, 3, 5, 6, 7, 0, 2], [0, 4, 1], [4, 0, 1]]:
        code(bytes(0x58 + r for r in regs))
        for esp in [0, 0xffff, 0x10000, 0x30000, 0x30001, 0x20ffe0, 0x20fff8,
                    0x20fffc, 0x20fffd, 0x210000, 0x80030000, 0xffffffff]:
            for seed in [1, 7, 51]:
                compare(gprs={4: esp}, seed=seed)
        for budget in range(1, len(regs) + 3):
            compare(gprs={4: 0x30000}, budget=budget)
        compare(gprs={4: 0x30000})
        x, y = compare(gprs={4: 0x30000}, count=True)
        rows.append({'workload': 'pop_' + '_'.join(map(str, regs)),
                     'baseline_arm64_instructions': x, 'candidate_arm64_instructions': y})
    # All indirect register targets, including CALL ESP's read-before-push rule.
    # One tiny target really returns through the production dynamic link cache.
    for reg in range(8):
        body = bytes([0xb8 + reg]) + struct.pack('<I', 0x11000) + bytes([0xff, 0xd0 | reg])
        code(body)
        stack = 0x11000 if reg == 4 else 0x1f0000
        for forced in [False, True]:
            for seed in range(8):
                compare(seed=seed, force_stack=stack if forced else None)
        for budget in range(1, 7):
            compare(budget=budget, force_stack=stack)
        compare()
        x, y = compare(count=True)
        rows.append({'workload': 'indirect_call_register_' + str(reg),
                     'baseline_arm64_instructions': x, 'candidate_arm64_instructions': y})
    # Memory target; guest stack aliases, invalid pushes, bounds crossings and
    # watched stores. The injected w11 clobber is a legal helper ABI behavior.
    code(bytes.fromhex('c706 00100100 ff16'))
    for esp in [0, 1, 0x10000, 0x30000, 0x30001, 0x1f0000, 0x210000,
                0x210004, 0x80030000, 0xffffffff]:
        for seed in range(12):
            compare(gprs={4: esp}, seed=seed, force_stack=esp)
    # Long chained call/return loop, with the target preserving ECX.
    target = bytes.fromhex('ba00100100')
    for loops in [1, 4, 32, 256]:
        body = b'\xb9' + struct.pack('<I', loops) + target + bytes.fromhex('ffd2 49 75fb')
        code(body)
        compare()
        x, y = compare(count=True)
        rows.append({'workload': 'chained_indirect_calls', 'loops': loops,
                     'baseline_arm64_instructions': x, 'candidate_arm64_instructions': y})
    assert old.clobbers and new.clobbers
    report = {'passed': True, 'cases': cases, 'full_guest_ram_and_cpu_state_equal': True,
              'ordered_faults_exact_retirement_and_host_stack_checked': True,
              'real_helper_return_w11_clobbers': {'baseline': old.clobbers, 'candidate': new.clobbers},
              'workloads': rows, 'state_sha256': digest.hexdigest(),
              'baseline_elf_sha256': hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
              'candidate_elf_sha256': hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
              'switch_performance_measured': False,
              'limits': 'Production ARM64 JIT/stack/SMC helpers; controlled guest call graph. '
                        'No gameplay frequency weighting, cycles, GPU, OS or full match.'}
    a.report.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report), flush=True)


if __name__ == '__main__':
    main()
