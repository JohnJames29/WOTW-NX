#!/usr/bin/env python3
"""Stage and verify a manual WOTW-NX upgrade without deleting old user data."""
import argparse, hashlib, json, os, shutil, struct, tempfile, time
from pathlib import Path
from runtime_controls import mapped_runtime, runtime_style

LAUNCHERS=('wotw_nx.nro','WOTW-NX-v0.80.0.nro','wotw_switch_full_r16.nro')

def digest(path):
    h=hashlib.sha256()
    with path.open('rb') as f:
        for b in iter(lambda:f.read(65536),b''):h.update(b)
    return h.hexdigest()

def plain(path):
    if path.is_symlink() or (hasattr(path,'is_junction') and path.is_junction()):
        raise ValueError('Linked folders are not supported; original files are unchanged.')

def complete(path):
    return (path/'default.xbe').is_file() and all((path/'game'/name).is_dir() for name in ('GFX','AUDMUSIC','AUDSoundFX'))

# v0.90 release defaults (unchanged in v0.91 and v0.92) applied to a preserved wotw.ini (a copy of the old file is kept).
V090_SETTINGS=(('renderer','deko3d'),('render_scale','100'),('kernels','1'),('clock_boost','0'))

def apply_v090_settings(path):
    lines=path.read_text(encoding='utf-8',errors='replace').splitlines();changes=[];seen=set()
    for i,line in enumerate(lines):
        key=line.split('#',1)[0].split(';',1)[0].split('=',1)[0].strip()
        for name,value in V090_SETTINGS:
            if key==name and '=' in line:
                seen.add(name);old=line.split('#',1)[0].split('=',1)[1].strip()
                if old!=value:lines[i]=name+'='+value;changes.append(name+': '+old+' -> '+value)
    for name,value in V090_SETTINGS:
        if name not in seen:lines.append(name+'='+value);changes.append(name+': (unset) -> '+value)
    if changes:path.write_text('\n'.join(lines)+'\n',encoding='utf-8')
    return changes

def migrate(sd_root,template,fail_after=None):
    root=sd_root.absolute();plain(root);root=root.resolve(strict=True)
    if not root.is_dir():raise ValueError('Choose the SD card root folder.')
    for parent in [root/'switch',root/'wotw_nx-backups']:
        if parent.exists():plain(parent)
    target=root/'switch/wotw_nx';legacy=root/'switch/Tom-and-Jerry-War-of-the-Whiskers'
    for folder in [target,legacy]:
        if folder.exists():plain(folder)
    source=target if complete(target) else legacy if complete(legacy) else None
    if source is None:raise ValueError('No complete prepared installation found. Use Setup-WOTW.exe first, or add your own extracted game files and run prepare_game.py.')
    new_runtime=(template/'wotw_nx.nro').read_bytes();runtime_style(new_runtime)
    end=struct.unpack_from('<I',new_runtime,24)[0];nacp=struct.unpack_from('<Q',new_runtime,end+24)[0]
    if new_runtime[end:end+4]!=b'ASET' or new_runtime[end+nacp+0x3060:end+nacp+0x3070].split(b'\0')[0]!=b'0.94.1':
        raise ValueError('The manual package must contain the actual v0.94.1 runtime.')
    old_launcher=next((source/name for name in LAUNCHERS if (source/name).is_file()),None)
    if old_launcher is None:raise ValueError('Existing launcher is missing; migration was not started.')
    style=runtime_style(old_launcher.read_bytes());new_runtime=mapped_runtime(new_runtime,style)
    files=[];directories=[];total=0
    for p in source.rglob('*'):
        plain(p)
        if p.is_dir():directories.append(p.relative_to(source));continue
        if not p.is_file():raise ValueError('Unsupported item in the existing installation.')
        relative=p.relative_to(source)
        if len(relative.parts)==1 and relative.name in LAUNCHERS:continue
        files.append((p,relative,p.stat().st_size,digest(p)));total+=p.stat().st_size
    # Avoid silently hiding saves/configuration placed in a second incomplete new
    # folder. A fresh package's NRO/readme/config files are safe to retain as backup.
    if source!=target and target.exists():
        extras=[p for p in target.rglob('*') if p.is_file() and (p.relative_to(target).parts[0] in ('_SAVES','_PROFILES') or p.name=='wotw.ini')]
        if extras:raise ValueError('Both installation folders contain user state. Back them up and use the Windows installer to resolve this upgrade.')
    required=total+len(new_runtime)+(32<<20)
    if shutil.disk_usage(root).free<required:raise ValueError('Not enough free space for a verified copy; original installation is unchanged.')
    backups=root/'wotw_nx-backups';backups.mkdir(exist_ok=True)
    checkpoint=Path(tempfile.mkdtemp(prefix='upgrade-',dir=backups));stage=checkpoint/'staged';stage.mkdir()
    copied=0
    try:
        for relative in directories:(stage/relative).mkdir(parents=True,exist_ok=True)
        for old,relative,size,expected in files:
            dest=stage/relative;dest.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(old,dest)
            if dest.stat().st_size!=size or digest(dest)!=expected or digest(old)!=expected:raise ValueError('Copy verification failed; original data is preserved.')
            copied+=1
            if fail_after is not None and copied>=fail_after:raise OSError('Injected migration copy failure')
        (stage/'wotw_nx.nro').write_bytes(new_runtime)
        settings_changes=[]
        if not (stage/'wotw.ini').exists():shutil.copy2(template/'wotw.ini',stage/'wotw.ini')
        else:
            backup=stage/'wotw.ini.pre-v090'
            if not backup.exists():shutil.copy2(stage/'wotw.ini',backup)   # keep the first (pre-v0.90) copy
            settings_changes=apply_v090_settings(stage/'wotw.ini')
        config=stage/'control_style.json';settings=json.loads(config.read_text()) if config.exists() else {};settings['style']=style
        config.write_text(json.dumps(settings,ensure_ascii=True)+'\n')
        if (template/'INSTALL.md').is_file():shutil.copy2(template/'INSTALL.md',stage/'INSTALL.md')
        if (stage/'wotw_nx.nro').read_bytes()!=new_runtime:raise ValueError('New launcher failed verification.')
        record={'phase':'verified','source_folder':source.name,'files':len(files),'preserved_sha256':{rel.as_posix():h for _,rel,_,h in files},'runtime_sha256':hashlib.sha256(new_runtime).hexdigest(),'style':style,'settings_changes':settings_changes}
        (checkpoint/'migration.json').write_text(json.dumps(record,indent=2)+'\n')
        previous=checkpoint/'previous-wotw_nx';target.parent.mkdir(exist_ok=True)
        if target.exists():target.rename(previous)
        try:stage.rename(target)
        except Exception:
            if previous.exists():previous.rename(target)
            raise
        # Retire known old launch entries only after the verified new folder is
        # committed. Original bytes and all user data remain available for rollback.
        if source==legacy:
            for name in LAUNCHERS:
                old=legacy/name
                if not old.is_file():continue
                runtime_style(old.read_bytes());expected=digest(old)
                retained=old.with_name(old.name+'.v080-backup-'+str(time.time_ns()));old.rename(retained)
                if digest(retained)!=expected:raise ValueError('Retained launcher could not be verified.')
        record['phase']='committed';(checkpoint/'migration.json').write_text(json.dumps(record,indent=2)+'\n')
        return {'folder':target,'backup':checkpoint,'style':style,'preserved_files':len(files),'settings_changes':settings_changes}
    except Exception:
        # Incomplete copies and the manifest stay outside switch/ for inspection;
        # originals are never deleted by this tool, including on failure.
        raise

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--sd-root',type=Path,required=True)
    p.add_argument('--package-dir',type=Path,default=Path(__file__).resolve().parent/'switch/wotw_nx');a=p.parse_args()
    try:
        result=migrate(a.sd_root,a.package_dir)
        print('Verified upgrade:',result['folder']);print('Retained rollback data:',result['backup']);print('Preserved control layout:',result['style'])
        for change in result['settings_changes']:print('wotw.ini v0.90 default:',change,'(previous file kept as wotw.ini.pre-v090)')
        return 0
    except (OSError,ValueError,KeyError) as error:print('Upgrade not completed:',error);return 1
if __name__=='__main__':raise SystemExit(main())
