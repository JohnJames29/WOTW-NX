"""Owned original music-pump and human-command/Tag gate execution.
Probe statuses come from complete native production audio bridges. No Xbox bytes
are exported. This is not full rounds, audible output or physical Tag gameplay.
"""
import argparse,json,hashlib,subprocess,struct
from pathlib import Path
from expert081_original_tests import Original
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import *

def probe(exe):
    text=subprocess.check_output([str(exe.resolve()),'--probe'],text=True)
    return json.loads(next(l for l in reversed(text.splitlines()) if l.startswith('{')))

def pump(image,status):
    r=Original(image);stream=0x2600000;file=stream+0x100;sv=stream+0x200;fv=stream+0x300;calls=[]
    r.p(0x1642914,'I',stream);r.p(0x1642910,'I',file);r.p(0x1642954,'I',1);r.p(0x1642958,'I',0)
    r.p(stream,'I',sv);r.p(file,'I',fv)
    entries={0x2f00000:('stream-status',8),0x2f00010:('file-status',8),0x2f00020:('file-work',4),0x2f00030:('discontinuity',4),0xaae9b:('flush',16),0x88ea0:('producer-slot',0)}
    r.p(sv+12,'I',0x2f00000);r.p(sv+20,'I',0x2f00030);r.p(fv+12,'I',0x2f00010);r.p(fv+36,'I',0x2f00020)
    def service(u,at,size,_):
        if at not in entries:return
        name,pop=entries[at];calls.append(name);sp=u.reg_read(UC_X86_REG_ESP)
        if name in ('stream-status','file-status'):r.p(r.g(sp+8),'I',status if name=='stream-status' else 2)
        u.reg_write(UC_X86_REG_EAX,0);u.reg_write(UC_X86_REG_ESP,sp+4+pop);u.reg_write(UC_X86_REG_EIP,r.g(sp))
    h=r.u.hook_add(UC_HOOK_CODE,service)
    r.run(0x891e0);r.u.hook_del(h)
    return {'playing':r.g(0x1642954),'producer_slot_queries':calls.count('producer-slot'),'calls':calls}

def controls(image,examples):
    r=Original(image);r.run(0x95660);collection=0x2900000;list_=collection+0x100;pad=list_+0x100
    r.p(r.master+0x4bc,'I',collection);r.p(collection+4,'I',list_);r.p(list_,'I',pad);r.p(r.master+0x1c912,'B',1)
    def mask(black=False,white=False,rt=False):return (0x1000 if black else 0)|(0x2000 if white else 0)|(0x8000 if rt else 0)
    def commands(current,old=0):
        r.p(pad+0xc2,'H',current);r.p(pad+0xc4,'H',old);lo=r.run(0x3e610,args=(0,));hi=r.u.reg_read(UC_X86_REG_EDX);return lo|(hi<<32)
    assert commands(mask(rt=True))&0x400
    assert commands(mask(rt=True),mask(rt=True))&0x800
    assert commands(0,mask(rt=True))&0x1000
    assert commands(mask(black=True))&0x18000==0x18000
    # Real Tag gate: current team leader must be human, Tag mode enabled, and
    # original White channel must have a rising edge. No host fighter swap.
    r.p(r.master+0x1c700,'I',r.actor);r.p(r.actor+0x701c,'B',0);r.p(r.actor+0x7020,'B',0);r.p(r.actor+0x7074,'B',0)
    def tag(mode,current,old):
        r.p(r.fe+0x507,'B',mode);r.p(pad+0xc2,'H',current);r.p(pad+0xc4,'H',old);r.p(r.stack+0x24,'II',0,0)
        r.u.reg_write(UC_X86_REG_ESP,r.stack);r.u.reg_write(UC_X86_REG_ESI,r.actor)
        r.u.emu_start(0x42ed2,0x42fd4,count=1000)
        assert r.u.reg_read(UC_X86_REG_EIP)==0x42fd4
        return r.g(r.stack+0x24)
    assert tag(1,mask(white=True),0)&0x20000
    assert not tag(0,mask(white=True),0)&0x20000
    assert not tag(1,mask(white=True),mask(white=True))&0x20000
    assert not tag(1,mask(black=True),0)&0x20000
    verified=0
    for row in examples:
        packet=bytes.fromhex(row['packet']);r.p(pad+0xc2,'H',0);r.p(pad+0xc4,'H',0)
        r.u.mem_write(pad+0xe0,packet);r.u.reg_write(UC_X86_REG_ESI,pad);r.u.reg_write(UC_X86_REG_ESP,r.stack)
        r.u.emu_start(0x139f5,0x13aec,count=1000) # Original Xbox packet -> button mask.
        current=r.g(pad+0xc2,'H');action=row['action']
        if action=='tag':assert tag(1,current,0)&0x20000 and not tag(0,current,0)&0x20000
        elif action=='block':assert commands(current)&0x400
        elif action=='taunt':assert commands(current)&0x18000==0x18000 and not tag(1,current,0)&0x20000
        else:assert not current&0xf000
        verified+=1
    return {'original_guard_press_hold_release':True,'original_taunt_rage_commands':True,'original_tag_mode_human_leader_edge_gate':True,'compiled_packets_executed_through_original_input':verified,'host_fighter_switch_bypassed':False}

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('image','baseline-probe','candidate-probe','input-report','report'):p.add_argument('--'+n,type=Path,required=True)
    a=p.parse_args();image=a.image.read_bytes();before=probe(a.baseline_probe);after=probe(a.candidate_probe)
    assert before['status_after_completed_flush']==0x40000 and not before['temporary_device_release_keeps_child']
    assert after['status_after_completed_flush']==0 and after['temporary_device_release_keeps_child']
    old=pump(image,before['status_after_completed_flush']);new=pump(image,after['status_after_completed_flush'])
    assert not old['playing'] and not old['producer_slot_queries']
    assert new['playing'] and new['producer_slot_queries']==3
    row={'passed':True,'owned_image_sha256':hashlib.sha256(image).hexdigest(),'original_pump':'000891E0','baseline_probe':before,'candidate_probe':after,
         'baseline_original_pump':old,'candidate_original_pump':new,'controls':controls(image,json.loads(a.input_report.read_text())['examples']),'full_game_rounds_or_physical_output_verified':False}
    a.report.write_text(json.dumps(row,indent=2)+'\n');print(json.dumps(row))
if __name__=='__main__':main()
