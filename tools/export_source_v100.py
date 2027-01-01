#!/usr/bin/env python3
"""Export public buildable source without owned game files, saves or private lifts."""
import argparse,hashlib,json,shutil
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
EXCLUDED={'source/engine/native/generated_regions.inc','source/engine/native/manifest.json','web/payload/wotw_nx.nro'}
def selected(path):
    rel=path.relative_to(ROOT).as_posix();parts=path.relative_to(ROOT).parts
    if rel in EXCLUDED or any(p in {'.git','__pycache__','node_modules','build','.build-temp','game','baseline','recovery','_PROFILES','_SAVES','.wotw-originals'} for p in parts):return False
    if path.suffix.lower() in {'.xbe','.iso','.xiso','.xmf','.xad','.xbd','.xbh','.xbk','.xmb','.xmh','.wav','.mp3','.ogg','.flac','.exe','.dll','.o','.elf','.nro','.nacp','.map','.zip','.pyc'} and rel!='web/payload/control.nacp':return False
    if parts[0]=='assets':
        return (parts[1] in {'switch_controls','unified_controls','startup'} or rel=='assets/public_icon.jpg' or path.suffix=='.json')
    if parts[0] in {'source','tools','tests','harness','licenses','docs','web','validation','.github'}:
        return path.suffix.lower() not in {'.png','.jpg','.jpeg','.ppm','.bmp','.dds','.bin'} or rel.startswith('web/payload/')
    return len(parts)==1 and (path.suffix in {'.py','.md','.ini'} or path.name in {'Makefile','.gitignore','requirements-dev.txt'})
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--out',type=Path,required=True);a=p.parse_args();out=a.out.resolve()
    if out.exists():raise ValueError('Use a new export directory; existing data will not be deleted')
    if ROOT==out or ROOT in out.parents:raise ValueError('Export outside the source tree')
    out.mkdir(parents=True);rows=[]
    for f in sorted(ROOT.rglob('*')):
        if not f.is_file() or not selected(f):continue
        if f.is_symlink():raise ValueError('Symlink in public source')
        rel=f.relative_to(ROOT);target=out/rel;target.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(f,target)
        b=target.read_bytes();rows.append({'path':rel.as_posix(),'bytes':len(b),'sha256':hashlib.sha256(b).hexdigest()})
    digest=hashlib.sha256(''.join(r['path']+'\0'+r['sha256']+'\n' for r in rows).encode()).hexdigest()
    (out/'SOURCE-MANIFEST.json').write_text(json.dumps({'version':'1.0.0','tree_sha256':digest,'files':rows,'private_game_translation_excluded':True},indent=2)+'\n')
    print(json.dumps({'source_files':len(rows),'bytes':sum(x['bytes'] for x in rows),'tree_sha256':digest}))
if __name__=='__main__':main()
