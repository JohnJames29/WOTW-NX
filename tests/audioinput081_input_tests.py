"""Actual compiled fillXInput shoulder sequences; HID acquisition is modeled."""
import argparse,json,struct,hashlib,sys
from pathlib import Path
from corrective081b_profile_tests import Profiles
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT))
from runtime_controls import FACE_PATCHES

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('candidate','report'):p.add_argument('--'+n,type=Path,required=True)
    a=p.parse_args();checks=0;examples=[]
    for layout in ('switch','ps2'):
        s=Profiles(a.candidate);e,u=s.e,s.u;s.put(s.fe,'I',4);frame=0
        if layout=='ps2':
            for at,ps,sw in FACE_PATCHES:
                assert struct.unpack('<I',u.mem_read(e.BASE+at,4))[0]==sw;u.mem_write(e.BASE+at,struct.pack('<I',ps))
        def read(port,kind,bits,new=True):
            nonlocal frame,checks
            if new:frame+=1
            s.pad(port,kind,bits);u.mem_write(e.symbol('gSwapCountE'),struct.pack('<I',frame))
            assert e.call(e.symbol('fillXInputEjj'),0x1000+port,0x90000)==1
            packet=bytes(u.mem_read(e.RAM+0x80000,24));checks+=1;return packet
        def shoulders(packet):return tuple(packet[10:14]) # Black,White,LT,RT
        for kind in (1,2,4,8,16):
            # All source/style changes pass through the unchanged neutral gate.
            read(0,kind,0);read(0,kind,0)
            if kind in (1,2,4):
                cases=[(64,(0,255,0,0),'tag'),(128,(0,0,0,255),'block'),(256,(0,0,0,0),'none'),(512,(0,0,0,0),'none'),(768,(255,0,0,0),'taunt')]
                for bits,want,action in cases:
                    result=read(0,kind,bits);assert shoulders(result)==want
                    examples.append({'layout':layout,'style':kind,'action':action,'packet':result.hex()});assert shoulders(read(0,kind,0))==(0,0,0,0)
            else:
                sl,sr=(1<<24,1<<25) if kind==8 else (1<<26,1<<27)
                for lead in (0,1,2,8,60):
                    for first in (sl,sr):
                        for _ in range(lead):
                            want=(0,0,0,255) if first==sr else (0,0,0,0)
                            assert shoulders(read(0,kind,first))==want
                        for _ in range(5):assert shoulders(read(0,kind,sl|sr))==(255,0,0,0)
                        for _ in range(4):assert shoulders(read(0,kind,sr if first==sl else sl))==(0,0,0,0)
                        assert shoulders(read(0,kind,0))==(0,0,0,0)
                assert shoulders(read(0,kind,sl))==(0,0,0,0)
                result=read(0,kind,0);assert shoulders(result)==(0,255,0,0)
                assert shoulders(read(0,kind,0,False))==(0,255,0,0)
                examples.append({'layout':layout,'style':kind,'action':'tag','packet':result.hex()})
                assert shoulders(read(0,kind,0))==(0,0,0,0)
                result=read(0,kind,sr);assert shoulders(result)==(0,0,0,255)
                examples.append({'layout':layout,'style':kind,'action':'block','packet':result.hex()});read(0,kind,0)
                result=read(0,kind,sl|sr);assert shoulders(result)==(255,0,0,0)
                examples.append({'layout':layout,'style':kind,'action':'taunt','packet':result.hex()});read(0,kind,0)
        # Two sideways humans plus two full pads; independent pending/held state.
        for port,kind in enumerate((8,16,1,4)):s.pad(port,kind,0)
        for port,kind in enumerate((8,16,1,4)):read(port,kind,0)
        assert shoulders(read(0,8,1<<24))==(0,0,0,0)
        assert shoulders(read(1,16,1<<27))==(0,0,0,255)
        assert shoulders(read(2,1,768))==(255,0,0,0)
        assert shoulders(read(3,4,64))==(0,255,0,0)
        assert shoulders(read(0,8,0))==(0,255,0,0)
    row={'passed':True,'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),'compiled_input_checks':checks,'examples':examples,
         'block_immediate':True,'tag_on_solo_release':True,'delayed_chords_consume_partial_releases':True,'four_independent_slots':True,
         'physical_tag_matches_or_radio_verified':False,'scope':__doc__}
    a.report.write_text(json.dumps(row,indent=2)+'\n');print(json.dumps({k:v for k,v in row.items() if k!='examples'}))
if __name__=='__main__':main()
