#!/usr/bin/env python3
"""Pack the authored 8-second CRT canvas sequence as bounded, lossless QOI deltas.

Frames come from tools/export_startup.mjs. Generated startup.bin is committed;
ordinary Switch builds need neither Chrome, Node nor Pillow.
"""
import argparse, hashlib, io, json, struct
from pathlib import Path
from PIL import Image, ImageChops

ROOT = Path(__file__).resolve().parents[1]

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--frames', type=Path, required=True)
    p.add_argument('--out', type=Path, default=ROOT/'assets/startup/startup.bin')
    a = p.parse_args()
    packed = bytearray(struct.pack('<8s4I', b'WTCRT01\0', 1280, 720, 8000, 240))
    previous = None
    report = []
    for i in range(240):
        image = Image.open(a.frames/f'{i:03}.png').convert('RGB')
        if image.size != (1280, 720): raise ValueError('Unexpected authored frame size')
        box = (0, 0, 1280, 720) if previous is None else ImageChops.difference(previous, image).getbbox()
        payload = b''; x = y = w = h = 0
        if box:
            x,y,r,b = box; w,h = r-x,b-y
            crop = image.crop(box); data = io.BytesIO(); crop.save(data, format='QOI')
            payload = data.getvalue()
            if Image.open(io.BytesIO(payload)).convert('RGB').tobytes() != crop.tobytes():
                raise ValueError('QOI round trip mismatch')
        packed += struct.pack('<I4HI', i*1000//30, x, y, w, h, len(payload)) + payload
        report.append({'frame':i,'ms':i*1000//30,'rect':[x,y,w,h],'bytes':len(payload),'rgb_sha256':hashlib.sha256(image.tobytes()).hexdigest()})
        previous = image
    a.out.write_bytes(packed)
    result = {'format':'WTCRT01','duration_ms':8000,'fps':30,'width':1280,'height':720,
              'bytes':len(packed),'sha256':hashlib.sha256(packed).hexdigest(),
              'html_sha256':hashlib.sha256((ROOT/'assets/startup/WOTW-NX_Legal_Screen.html').read_bytes()).hexdigest(),
              'frames':report}
    a.out.with_suffix('.json').write_text(json.dumps(result, indent=2)+'\n')
    print(f'PASS 240 lossless delta frames; {len(packed):,} packed bytes; {result["sha256"]}')

if __name__ == '__main__': main()
