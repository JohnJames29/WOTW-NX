"""Production M2/M1 hook -> original 43594 command consumption -> original
3E290 and 38950 combat filters -> actual fighter+7060/7064 output.
Owned executable/trampolines remain private. World motion between the tactical
seam and consumption is skipped, weapon scanning is an explicit no-item world
boundary. This is command integration, not a complete simulated combat match.
"""
import argparse,hashlib,json,re,struct
from pathlib import Path
from corrective081b_live_bridge_tests import Rig
from corrective081b_io import Files

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('candidate','image','trampolines','native-log','report'):p.add_argument('--'+n,type=Path,required=True)
    a=p.parse_args();meta=json.loads(re.search(r'BRIDGE_MAP (.*)',a.native_log.read_text()).group(1));rows=[]
    for native in (True,False):
        r=Rig(a.candidate,a.image.read_bytes(),a.trampolines.read_bytes(),meta,native);e=r.e;u=r.u
        files=Files(e);u.mem_write(files.profiles()+256,struct.pack('<i',-1))
        human=r.master+0x4e0;cpu=human+0x7080;descriptor=0x2600000;targetslot=0x2601000
        r.p(r.master+0x1c8e4,'B',2);r.p(r.master+0x1c8ec,'I',0x2700000)
        for i,f in enumerate((human,cpu)):
            r.p(f+0x7023,'2B',1,1);r.p(f+0x7074,'B',i);r.p(f+0x701c,'B',i);r.p(f+0x701e,'B',i);r.p(f+0x7020,'B',0 if i==0 else 0x63)
            r.p(f+0x559c,'f',100);r.p(f+0x6c8c,'f',.5);r.p(f+0x556f,'B',0x63);r.p(f+0x5510,'B',0x15)
        r.p(cpu+0x109c,'I',cpu);r.p(cpu+0x10b0,'I',targetslot);r.p(targetslot,'I',human);r.p(cpu+0x10b4,'I',descriptor)
        r.p(cpu+0x1100,'I',cpu+0x6f9c);r.p(cpu+0x5574,'I',human)
        r.p(cpu+0x7038,'I',human)
        r.p(cpu+0x584+0x64,'I',targetslot);r.global_('L16gMatchDifficultyE',3);u.mem_write(e.symbol('L11gMatchReadyE'),b'\1')
        # Only motion/world preparation is skipped; real command functions and
        # eligibility predicates run unchanged, including target grab predicates.
        r.write(0x42ed8,b'\xe9'+struct.pack('<i',0x43594-0x42edd))
        r.write(0x435cb,b'\xe9'+struct.pack('<i',0x18000-0x435d0))
        r.write(0x34150,bytes.fromhex('b863000000 c20800')) # no loose weapon in this fixture
        r.write(0x17700,bytes.fromhex('d9ee e9')+struct.pack('<i',0x42ece-0x17707))
        traces={};filtered={}
        for style in ('neutral','repeat','block','rush','retreat','evasive'):
            e.call(e.symbol('loadAdaptiveModel'));counts={};commands=[];rejected=0
            for tick in range(1200):
                phase=tick%96;attacking=style in ('repeat','rush') and phase<24
                action=0 if attacking else 0x11 if style=='block' and phase<66 else 0x15
                x=1 if style not in ('rush','retreat') else (1.5-(tick%48)*.02 if style=='rush' else 2.5+(tick%48)*.02)
                z=(tick%48)*.02 if style in ('retreat','evasive') else 0
                r.p(human+0x6f9c,'3f',x,0,z);r.p(human+0x5510,'B',action);r.p(cpu+0x5510,'B',0x15)
                r.p(cpu+0x6f9c,'3f',0,0,0);r.p(cpu+0x5508,'I',0);r.p(cpu+0x7068,'I',0)
                if style=='evasive':r.p(human+0x5510,'B',0x11)
                r.global_('L10gSwapCountE',tick);r.p(r.stack+0x24,'2I',0x10 if style=='evasive' and phase%12==0 else 0,0)
                r.p(r.stack+0x2c,'f',1);r.p(r.stack+0x34,'f',0)
                r.run(0x17700,regs={6:cpu})
                actual=r.g(cpu+0x7060,'I');commands.append(actual&0xc1f1f)
                for bit,name in ((0x10,'X'),(8,'Y'),(2,'grab'),(4,'jump'),(0x400,'guard'),(0x800,'hold'),(0x1000,'unguard')):
                    counts[name]=counts.get(name,0)+bool(actual&bit)
            traces[style]=commands;filtered[style]=counts;print('production-combat',native,style,counts,flush=True)
        assert filtered['neutral']['X']+filtered['neutral']['Y']>0
        assert filtered['repeat']['guard']>filtered['neutral']['guard'] and filtered['repeat']['jump']>0
        assert filtered['block']['grab']>filtered['neutral']['grab']
        assert traces['evasive']!=traces['neutral']
        # Original safety/animation filter still rejects new starts when its
        # actor inhibition flag is set, rather than the host forcing an action.
        blocked=0
        for state in (0x15,0x11):
            r.p(cpu+0x5510,'B',state);r.p(cpu+0x7068,'I',0x800)
            r.p(r.stack+0x24,'2I',0xc001b,0);r.p(r.stack+0x14,'f',0)
            r.run(0x43594,regs={6:cpu});assert not (r.g(cpu+0x7060,'I')&0x1b);blocked+=1
        rows.append({'tier':'M2' if native else 'M1','filtered_commands_by_style':filtered,'original_inhibition_cases':blocked,'frames':7200})
    assert rows[0]['filtered_commands_by_style']==rows[1]['filtered_commands_by_style']
    report={'passed':True,'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),'runs':rows,'same_original_filters_both_tiers':True,'full_combat_balance_or_physical_switch_verified':False,'scope':__doc__}
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
if __name__=='__main__':main()
