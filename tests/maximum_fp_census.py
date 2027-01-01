"""Static opcode census of the user's XBE; never a dynamic hotness claim."""
import argparse, collections, hashlib, json, struct
from pathlib import Path
import capstone

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--xbe',required=True);p.add_argument('--report',required=True)
    a=p.parse_args();data=Path(a.xbe).read_bytes();base=struct.unpack_from('<I',data,0x104)[0]
    n,table=struct.unpack_from('<II',data,0x11c)
    md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32);md.skipdata=True
    counts=collections.Counter();runs=collections.Counter();integer_sites=[];total=0
    for i in range(n):
        flags,va,vs,offset,size=struct.unpack_from('<5I',data,table-base+56*i)
        if not flags&4:continue
        run=0
        for insn in md.disasm(data[offset:offset+size],va):
            total+=1
            fp=insn.mnemonic.startswith('f') and insn.bytes[0] in range(0xd8,0xe0)
            if fp:
                run+=1;counts[insn.mnemonic]+=1
                if insn.mnemonic.startswith(('fild','fist')) and len(integer_sites)<40:
                    integer_sites.append({'address':hex(insn.address),'mnemonic':insn.mnemonic,'operands':insn.op_str})
            elif run:runs[run]+=1;run=0
        if run:runs[run]+=1
    Path(a.report).write_text(json.dumps({'description':__doc__,'sha256':hashlib.sha256(data).hexdigest(),
        'decoded_instructions':total,'fp_opcodes':dict(counts.most_common()),
        'consecutive_fp_run_lengths':dict(sorted(runs.items())),
        'integer_conversion_examples':integer_sites},indent=2)+'\n')
    print('Static x87:',sum(counts.values()),'runs:',sum(runs.values()),'short runs:',sum(v for k,v in runs.items() if k<3),flush=True)
if __name__=='__main__':main()
