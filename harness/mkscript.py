#!/usr/bin/env python3
"""Generate harness input scripts from a compact step list.
Steps: 'wait N', 'press BTN [player]', 'hold BTN N [player]', 'stick LX LY N [player]', 'capture NAME', 'connect MASK', 'name TEXT', 'quit'.
Times are frames; each press holds 6 frames then releases and waits 20 frames."""
import sys
def build(steps, start=0):
    out=[]; f=start
    for st in steps:
        p=st.split()
        if not p: continue
        op=p[0]
        if op=='at': f=int(p[1])
        elif op=='wait': f+=int(p[1])
        elif op=='press':
            pl=p[2] if len(p)>2 else '1'
            out.append(f"{f} P{pl} {p[1]}"); f+=6; out.append(f"{f} P{pl} -"); f+=20
        elif op=='hold':
            pl=p[3] if len(p)>3 else '1'
            out.append(f"{f} P{pl} {p[1]}"); f+=int(p[2]); out.append(f"{f} P{pl} -")
        elif op=='stick':
            pl=p[4] if len(p)>4 else '1'
            out.append(f"{f} P{pl} - {p[1]} {p[2]} 0 0"); f+=int(p[3]); out.append(f"{f} P{pl} - 0 0 0 0")
        elif op=='capture': out.append(f"{f} CAPTURE {p[1]}")
        elif op=='connect': out.append(f"{f} CONNECT {p[1]}")
        elif op=='name': out.append(f"{f} NAME {p[1]}")
        elif op=='docked': out.append(f"{f} DOCKED")
        elif op=='handheld': out.append(f"{f} HANDHELD")
        elif op=='poke': out.append(f"{f} POKE {p[1]}")
        elif op=='dump': out.append(f"{f} DUMP {p[1]}")
        elif op=='mashb':
            # mashb SEED FRAMES [player]: combat input without A (A is BACK/QUIT in menus)
            import random
            rng=random.Random(int(p[1])); n=int(p[2]); pl=p[3] if len(p)>3 else '1'
            end=f+n; btns=['B','X','Y','R','L','-','B+X','B']
            while f<end:
                b=rng.choice(btns); lx=rng.choice([0,0,32000,-32000,20000,-20000]); ly=rng.choice([0,0,32000,-32000,20000,-20000])
                out.append(f"{f} P{pl} {b} {lx} {ly} 0 0"); f+=rng.randint(4,18)
            out.append(f"{f} P{pl} - 0 0 0 0")
        elif op=='mashc':
            # mashc SEED FRAMES [player]: attacks and movement only (no tag/berserk/menu buttons)
            import random
            rng=random.Random(int(p[1])); n=int(p[2]); pl=p[3] if len(p)>3 else '1'
            end=f+n; btns=['B','X','B','X','-']
            while f<end:
                b=rng.choice(btns); lx=rng.choice([0,0,32000,-32000,20000,-20000]); ly=rng.choice([0,0,32000,-32000,20000,-20000])
                out.append(f"{f} P{pl} {b} {lx} {ly} 0 0"); f+=rng.randint(4,18)
            out.append(f"{f} P{pl} - 0 0 0 0")
        elif op=='mash':
            # mash SEED FRAMES [player]: deterministic pseudo-random combat input
            import random
            rng=random.Random(int(p[1])); n=int(p[2]); pl=p[3] if len(p)>3 else '1'
            end=f+n; btns=['A','B','X','Y','R','L','-','-','A+X','B+X']
            while f<end:
                b=rng.choice(btns); lx=rng.choice([0,0,32000,-32000,20000,-20000]); ly=rng.choice([0,0,32000,-32000,20000,-20000])
                out.append(f"{f} P{pl} {b} {lx} {ly} 0 0"); f+=rng.randint(4,18)
            out.append(f"{f} P{pl} - 0 0 0 0")
        elif op=='quit': out.append(f"{f} QUIT")
        else: raise SystemExit('bad step '+st)
    return out, f
if __name__=='__main__':
    steps=[l.strip() for l in open(sys.argv[1]) if l.strip() and not l.startswith('#')]
    out,f=build(steps)
    open(sys.argv[2],'w').write('\n'.join(out)+'\n')
    print('frames',f)
