#!/usr/bin/env python3
"""Scenario generator for the v0.95 achievement tests (harness scripts, see mkscript.py).
quick(): Quick Game single match from the main menu of a profile (fixture with a profile).
Team records: front end +0x4A4 + team*0x17: +4+member power (0..5), +0xB+member character.
Setup records: setup(+0x30) +0x2DD8 + player*0x84 type (0 human, 1 CPU, 2 off); +0x31E8 + player*0x84 copy.
"""
import sys
FE='*15C470C+4D4*'
HEAD="""connect 1
at 1100
press PLUS
wait 60
press B
wait 150
press B
wait 90
wait 26
poke 16A245:01010101010101010101010101
poke 16A23A:0101010101010101010101
wait 2
press DOWN
wait 30
press B
wait 90
"""
def quick(arena, players, tag=False, unlimited=True, extra=()):
    """players: list of (type, team, character, power) for player slots 0..3; type 0 human 1 cpu 2 off."""
    out=[HEAD]
    if tag: out.append(f"poke {FE}+30*+A0:02\n")
    for i in range(4):
        t,team,ch,pw=players[i] if i<len(players) else (2,i,0,0)
        out.append(f"poke {FE}+30*+{0x2DD8+i*0x84:X}:{t:02X}\n")
        out.append(f"poke {FE}+30*+{0x31E8+i*0x84:X}:{team:02X}\n")
    for team in range(4):
        mem=[p for p in players if p[1]==team and p[0]<2]
        for m,(t,tm,ch,pw) in enumerate(mem):
            out.append(f"poke {FE}+{0x4A4+team*0x17+0xB+m:X}:{ch:02X}\n")
            out.append(f"poke {FE}+{0x4A4+team*0x17+4+m:X}:{pw:02X}\n")
    out.append("poke 16A264:FFFFFFFF\n" if unlimited else "")
    out.append(f"poke {FE}+501:{arena:02X}\n")
    for e in extra: out.append(e+"\n")
    out.append("wait 10\ncapture setup\npress PLUS\nwait 150\ncapture arena\npress B\nwait 400\ncapture fight\n")
    return ''.join(out)
if __name__=='__main__':
    print(quick(int(sys.argv[1]),[(1,0,0,5),(1,1,1,5)]),end='')
