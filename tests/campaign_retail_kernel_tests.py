"""Replay additional original game kernels through both production ARM64 engines.

Matrix conversion/multiplication, basis normalization, vector distance and object
list loops are identified from original instruction semantics. These controlled
kernel inputs are not a captured match, and no runtime frequency is invented.
The report contains hashes/addresses/counts, never original executable bytes.
"""
import argparse
import hashlib
import json
import random
import struct
from pathlib import Path
from jit_workload_tests import setup
from maximum_fp_retail_math_tests import load, symbol
from unicorn.arm64_const import UC_ARM64_REG_X8, UC_ARM64_REG_FPCR, UC_ARM64_REG_FPSR

KERNELS = [
    (0x11750, 'expand_3x3_to_4x4', 'math'),
    (0x117b0, 'multiply_4x4_with_temporary_result', 'math'),
    (0x119f0, 'normalize_three_basis_vectors', 'math'),
    (0x11bd0, 'distance_between_two_vectors', 'math'),
    (0x13430, 'count_masked_object_list_entries', 'objects'),
    (0x13530, 'set_object_list_flag_bf', 'objects'),
    (0x13560, 'set_object_list_flag_c0', 'objects'),
]


def fixture(entry, values, size, alias):
    ram = bytearray(0x50000)  # guest addresses 0x1b0000..0x1fffff
    def put(at, fmt, *args):
        struct.pack_into(fmt, ram, at-0x1b0000, *args)
    a, b, out = 0x1d0000, 0x1d0200, 0x1d0400
    if alias == 1:
        out = a
    elif alias == 2:
        out = b
    floats = (values*128)[:128]
    put(a, '<128f', *floats)
    put(b, '<128f', *reversed(floats))
    args = {0x11750: [out, a], 0x117b0: [out, a, b], 0x119f0: [a],
            0x11bd0: [a, b]}.get(entry, [0x100])
    ecx = a
    if entry in (0x13430, 0x13530, 0x13560):
        ecx = 0x1b0000
        put(ecx, '<4I', 0, 0x1b1000, 0xdeadbeef, size)
        for index in range(size):
            obj = 0x1b2000 + index*0x100
            put(0x1b1000+index*4, '<I', obj)
            put(obj+0xcc, '<I', [0, 0x100, 0xffffffff, 0x400][index%4])
            put(obj+0xbc, '<I', 0xa5a5a5a5)
    put(0x1f0000, '<'+str(len(args)+1)+'I', 0x18000, *args)
    regs = [a, ecx, b, out, 0x1f0000, 0x1d0800, a, b]
    return ram, regs


def execute(engine, entry, values, cw, size=4, alias=0):
    u = engine.uc
    engine.call(engine.symbol('GuestMemoryClearFault'))
    engine.call(symbol(engine, '_ZN2tj6engine22X87FastInvalidateImageEPKh'), engine.CPU+40)
    ram, regs = fixture(entry, values, size, alias)
    u.mem_write(engine.RAM+0x1a0000, bytes(ram))
    cpu = bytearray(276)
    struct.pack_into('<10I', cpu, 0, *regs, entry, 2)
    struct.pack_into('<H', cpu, 40, cw)
    struct.pack_into('<H', cpu, 48, 0xffff)
    u.mem_write(engine.CPU, bytes(cpu))
    u.reg_write(UC_ARM64_REG_FPCR, 0)
    u.reg_write(UC_ARM64_REG_FPSR, 0)
    u.reg_write(UC_ARM64_REG_X8, engine.CPU+0x2000)
    engine.call(symbol(engine, '_ZN2tj6engine3RunERNS0_8CpuStateEjm'), engine.CPU, 0x18000, 100000)
    instructions = engine.count
    result = bytes(u.mem_read(engine.CPU+0x2000, 24))
    kind, address, detail = struct.unpack_from('<III', result)
    assert kind == 0, (hex(entry), kind, hex(address), hex(detail))
    steps = struct.unpack_from('<Q', result, 16)[0]
    fp = (u.reg_read(UC_ARM64_REG_FPCR), u.reg_read(UC_ARM64_REG_FPSR))
    engine.call(symbol(engine, '_ZN2tj6engine17X87FastFlushImageEPh'), engine.CPU+40)
    state = bytes(u.mem_read(engine.CPU, 276)) + result
    # Every mapped guest byte is compared, including original code/data, all
    # object list entries, aliased outputs and the complete guest stack.
    memory = bytes(u.mem_read(engine.RAM, 0x200000))
    return state, memory, fp, instructions, steps


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ['baseline', 'candidate', 'xbe', 'report']:
        parser.add_argument('--'+name, type=Path, required=True)
    args = parser.parse_args()
    raw = args.xbe.read_bytes()
    old, new = setup(args.baseline), setup(args.candidate)
    for engine in [old, new]:
        load(engine, raw)
    randomizer = random.Random(0x49434534)
    vectors = [[0., 0., 0., 0.], [1., 0., 0., 1.], [1., 2., -3., .5],
               [1e-37, -1e-37, -0., 1.]]
    vectors += [[randomizer.uniform(-100, 100) for _ in range(16)] for _ in range(6)]
    cws = [0x027f, 0x017f, 0x037f, 0x067f, 0x0a7f, 0x0e7f]
    rows, total = [], 0
    for entry, name, family in KERNELS:
        cases = [(v, cw, 4, alias) for cw in cws for v in vectors
                 for alias in ([0, 1, 2] if entry in [0x11750, 0x117b0] else [0])] if family == 'math' else [
                     (vectors[2], 0x027f, size, 0) for size in [0, 1, 2, 3, 4, 16, 64, 256]]
        before = after = steps = 0
        digest = hashlib.sha256()
        for values, cw, size, alias in cases:
            execute(old, entry, values, cw, size, alias)
            execute(new, entry, values, cw, size, alias)
            a = execute(old, entry, values, cw, size, alias)
            b = execute(new, entry, values, cw, size, alias)
            assert a[:3] == b[:3] and a[4] == b[4], (hex(entry), cw, size, alias,
                'CPU/memory/FPSR/FPCR/result/retirement mismatch')
            total += 1
            digest.update(b[0]); digest.update(b[1]); digest.update(struct.pack('<II', *b[2]))
            if cw == 0x027f:
                before += a[3]; after += b[3]; steps += a[4]
        row = {'entry': hex(entry), 'kernel': name, 'cases': len(cases),
               'normal_cw_baseline_arm64_instructions': before,
               'normal_cw_candidate_arm64_instructions': after,
               'normal_cw_guest_steps': steps, 'result_sha256': digest.hexdigest(),
               'gameplay_execution_frequency': None}
        rows.append(row)
        print(json.dumps(row), flush=True)
    report = {'passed': True, 'cases': total, 'kernels': rows,
              'baseline_elf_sha256': hashlib.sha256(args.baseline.read_bytes()).hexdigest(),
              'candidate_elf_sha256': hashlib.sha256(args.candidate.read_bytes()).hexdigest(),
              'xbe_sha256': hashlib.sha256(raw).hexdigest(),
              'test_sha256': hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
              'guest_bytes_compared_per_case': 0x200000,
              'switch_performance_measured': False,
              'runtime_frequency_known': False,
              'scope': __doc__,
              'limits': 'Production ELF/decode/JIT/helper/chaining under Unicorn; controlled kernel inputs. Horizon/allocator/log APIs stubbed. Counts exclude cold compilation. No captured gameplay or GPU simulation; no cycle/FPS or gameplay-weighted aggregate.'}
    args.report.write_text(json.dumps(report, indent=2)+'\n')


if __name__ == '__main__':
    main()
