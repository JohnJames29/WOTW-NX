"""Summarize bounded in-chain samples without inventing whole-game frequencies."""
import argparse
import collections
import hashlib
import json
import re
import struct
from pathlib import Path

KV=re.compile(r'([A-Za-z][A-Za-z0-9_-]*)=([^\s;]+)')
KERNELS={0x11750:'3x3-to-4x4 conversion',0x117b0:'4x4 matrix multiplication',
         0x119f0:'basis normalization',0x11bd0:'vector distance',
         0x13430:'object-list mask count',0x13530:'object-list flag update BF',
         0x13560:'object-list flag update C0'}
ARENAS={'GFX/CABIN/CABIN.XMF':'Snow/Ice','GFX/WILDWEST/WEST.XMF':'Wild West',
        'GFX/SHIP/SHIP.XMF':'Ship','GFX/KITCHEN/KITCHEN.XMF':'Kitchen'}


def parse(text):
    windows=[];current=None;arena='front-end/unassigned';epoch=0
    for line in text.splitlines():
        if line.startswith('[file]'):
            match=re.search(r'OPEN\s+(.*?)\s+->',line)
            if match:
                resource=re.sub(r'^[A-Za-z]:/','',match[1].replace('\\','/')).lstrip('/').upper()
                if resource in ARENAS:arena=ARENAS[resource];epoch+=1
                elif resource=='AUDMUSIC/HMFILES/COTTCLUB.XMH' and arena!='front-end/unassigned':
                    arena='front-end/unassigned';epoch+=1
        if not line.startswith('[block-profile]'):continue
        fields=dict(KV.findall(line))
        if 'swaps' in fields and 'samples' in fields:
            current={'swaps':int(fields['swaps']),'metadata':fields,'top_blocks':[],
                     'resource_epoch':arena,'epoch':epoch}
            for key in ['starts','samples','cancelled','drops','clockReads','invalidLedger','crossedWindows']:
                current[key]=int(fields.get(key,0))
            windows.append(current)
        elif 'top' in fields:
            if current is None:raise ValueError('Block row has no preceding window header')
            row={'rank':int(fields['top']),'eip':int(fields['eip'],16),
                 'samples':int(fields['samples']),'guestOps':int(fields['guestOps'])}
            for key in ['rawWallMs','nestedMs','ownMs']:row[key]=float(fields[key])
            for key in ['minTicks','maxTicks','lifetimeMinTicks','lifetimeMaxTicks']:
                if key in fields:row[key]=int(fields[key])
            assert row['samples']>0 and row['nestedMs']>=0 and row['ownMs']>=0
            assert abs(row['rawWallMs']-row['nestedMs']-row['ownMs'])<0.000003
            current['top_blocks'].append(row)
    total=collections.Counter();blocks={}
    for w in windows:
        for key in ['starts','samples','cancelled','drops','clockReads','invalidLedger','crossedWindows']:
            total[key]+=w[key]
        for row in w['top_blocks']:
            dst=blocks.setdefault(row['eip'],{'eip':hex(row['eip']),'reported_windows':0,
                'reported_samples':0,'reported_guest_ops':0,'reported_raw_wall_ms':0.,
                'reported_nested_ms':0.,'reported_own_ms':0.})
            dst['reported_windows']+=1;dst['reported_samples']+=row['samples']
            dst['reported_guest_ops']+=row['guestOps']
            for key,out in [('rawWallMs','reported_raw_wall_ms'),('nestedMs','reported_nested_ms'),('ownMs','reported_own_ms')]:
                dst[out]+=row[key]
    ranked=sorted(blocks.values(),key=lambda r:r['reported_own_ms'],reverse=True)
    groups={}
    for w in windows:
        group=groups.setdefault(w['resource_epoch'],{'windows':0,'completed_samples':0,
            'cancelled_samples':0,'table_drops':0,'invalid_ledger':0,'reported_top_blocks':{}})
        group['windows']+=1;group['completed_samples']+=w['samples'];group['cancelled_samples']+=w['cancelled']
        group['table_drops']+=w['drops'];group['invalid_ledger']+=w['invalidLedger']
        for row in w['top_blocks']:
            b=group['reported_top_blocks'].setdefault(hex(row['eip']),{'reported_samples':0,'reported_own_ms':0.})
            b['reported_samples']+=row['samples'];b['reported_own_ms']+=row['ownMs']
    for group in groups.values():
        group['reported_top_blocks']=[{'eip':eip,**row} for eip,row in sorted(
            group['reported_top_blocks'].items(),key=lambda item:item[1]['reported_own_ms'],reverse=True)]
    return {'windows':windows,'window_count':len(windows),'totals':dict(total),
            'resource_epoch_summaries':groups,
            'reported_top_block_aggregates':ranked,'complete_block_histogram_exported':False,
            'limits':['Only the top 16 sampled blocks in each printed window are available. '
                      'A block absent from a window is unreported, not zero execution.',
                     'Samples attribute the preceding block body plus its outgoing/next-entry seam. '
                      'Native prologue/gate/timestamp overhead and OS descheduling remain included.',
                     'Nested exclusive ledger time is subtracted only when phase timing is enabled. '
                      'Helper sample estimates overlap JIT and must not be added.',
                     'Cancellation at chain returns and bounded-table drops create selection bias. '
                      'Reported totals are not a complete guest instruction census or CPU cycle profile.',
                     'Clock-pair calibration is not full boundary calibration; no guessed correction '
                      'or extrapolated Switch FPS is applied.',
                     'Arena labels follow observed resource opens, not exact match boundaries. '
                      'Close-window attribution can cross loading or match transitions.']}


def annotate(report,raw):
    from capstone import Cs,CS_ARCH_X86,CS_MODE_32,CS_OP_MEM
    md=Cs(CS_ARCH_X86,CS_MODE_32);md.detail=True
    u=lambda at:struct.unpack_from('<I',raw,at)[0];base=u(0x104);sections=[]
    for i in range(u(0x11c)):
        at=u(0x120)-base+i*56;_,va,_,off,size=struct.unpack_from('<5I',raw,at)
        sections.append((va,off,size))
    for row in report['reported_top_block_aggregates']:
        pc=int(row['eip'],16);data=None
        for va,off,size in sections:
            if va<=pc<va+size:data=raw[off+pc-va:off+min(size,pc-va+1024)];break
        if data is None:
            row['original_executable_location']='outside supplied raw sections';continue
        instructions=[];counts=collections.Counter();calls=[]
        for ins in md.disasm(data,pc):
            instructions.append(ins)
            if ins.mnemonic.startswith('f'):counts['x87']+=1
            elif any('xmm' in ins.reg_name(op.reg) for op in ins.operands if op.type==1):counts['sse']+=1
            else:counts['integer_or_control']+=1
            if any(op.type==CS_OP_MEM for op in ins.operands):counts['instructions_with_memory_operand']+=1
            if ins.mnemonic=='call':calls.append({'address':hex(ins.address),'operand':ins.op_str})
            if len(instructions)>=64 or ins.mnemonic.startswith(('j','ret','call','loop')):break
        row['original_code_view']={'decoded_instructions':len(instructions),'classes':dict(counts),
            'direct_or_indirect_calls':calls,
            'sha256':hashlib.sha256(b''.join(bytes(i.bytes) for i in instructions)).hexdigest(),
            'runtime_code_bytes_captured':False}
        if pc in KERNELS:row['verified_kernel_entry']=KERNELS[pc]
    report['original_executable_sha256']=hashlib.sha256(raw).hexdigest()
    report['limits'].append('Opcode annotations describe the supplied original executable, not captured '
                            'runtime bytes. Unknown function ownership and game subsystems remain unknown.')


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--log',type=Path,required=True);p.add_argument('--out',type=Path,required=True)
    p.add_argument('--xbe',type=Path)
    a=p.parse_args();raw=a.log.read_bytes();r=parse(raw.decode('utf-8-sig'))
    r['log_sha256']=hashlib.sha256(raw).hexdigest()
    if a.xbe:annotate(r,a.xbe.read_bytes())
    a.out.write_text(json.dumps(r,indent=2)+'\n',encoding='utf-8')
    print(json.dumps({'windows':r['window_count'],'reported_distinct_blocks':len(r['reported_top_block_aggregates']),
                      'totals':r['totals'],'complete_histogram':False}))


if __name__=='__main__':main()
