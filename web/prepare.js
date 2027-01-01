import {checkXmf,safePath} from './core.js';
export async function sha256(bytes){return [...new Uint8Array(await crypto.subtle.digest('SHA-256',bytes))].map(n=>n.toString(16).padStart(2,'0')).join('');}
const decode=bytes=>String.fromCharCode(...bytes);
const encode=text=>Uint8Array.from(text,c=>c.charCodeAt(0));
function requireRange(bytes,at,n,label){if(!Number.isSafeInteger(at)||!Number.isSafeInteger(n)||at<0||n<0||at>bytes.length||n>bytes.length-at)throw Error('Incomplete or invalid '+label);}
export async function prepareXbe(input,profile){
 const b=new Uint8Array(input),v=new DataView(b.buffer,b.byteOffset,b.byteLength);
 requireRange(b,0,0x178,'Xbox executable header');if(decode(b.subarray(0,4))!=='XBEH')throw Error('Incorrect platform: expected an Xbox executable');
 const u=p=>v.getUint32(p,true),base=u(0x104),count=u(0x11c),table=u(0x120)-base;
 if(count>128)throw Error('Unsupported Xbox section count');requireRange(b,table,count*56,'section table');
 for(let i=0;i<count;i++)requireRange(b,u(table+i*56+12),u(table+i*56+16),'Xbox section');
 if(base!==profile.base||u(0x128)!==profile.entry||u(0x158)!==profile.thunk||count!==profile.sections.length)throw Error('Unsupported but structurally valid Xbox executable revision');
 // Normalize known old layouts before checking loaded game bytes. Never patch
 // unknown code or accept a different revision solely because it has a valid header.
 const names=profile.namePatches.map(p=>decode(b.subarray(p.offset,p.offset+4)));
 if(names.every((n,i)=>n===profile.namePatches[i].legacy))for(const p of profile.namePatches)b.set(encode(p.original+'\0'),p.offset);
 else if(!names.every((n,i)=>n===profile.namePatches[i].original))throw Error('Unsupported executable button table');
 const t=profile.text;
 function transform(fn){for(let lang=0;lang<t.languages;lang++)for(let row=0;row<t.records;row++){
  const at=t.table+(lang*t.records+row)*t.stride;requireRange(b,at,t.stride,'localized text');
  const bytes=b.subarray(at,at+t.stride),zero=bytes.indexOf(0);if(zero<0)throw Error('Invalid localized text record');
  const original=decode(bytes.subarray(0,zero)),text=fn(original,lang,row);if(text===original)continue;const replacement=encode(text);
  if(replacement.length>=t.stride)throw Error('Localized prompt exceeds reserved space');bytes.fill(0);bytes.set(replacement);
 }}
 transform((s,l,row)=>{
  if(s.includes('Nintendo Switch')){for(const [lang,r,a,c] of t.platformRules)if(l===lang&&(r===-1||r===row))s=s.replaceAll(c,a);s=s.replaceAll('Nintendo Switch','Xbox');}
  if(t.plusRecords.includes(row)&&!s.startsWith('TEMP ')){
   if(l===0&&(row===0||row===110)&&['PRESS + OR A','PRESS + / A'].includes(s))return 'PRESS START BUTTON';
   s=s.replaceAll('+ OR A','START').replaceAll('+ / A','START');
   const token=t.titleTokens.find(([lang,r])=>lang===l&&r===row);
   if(token&&token[2]>=0&&s[token[2]]==='A'&&!s.includes('START')&&!s.includes('+'))s=s.slice(0,token[2])+'START'+s.slice(token[2]+1);
   s=s.replaceAll('+','START');
  }return s;
 });
 for(let i=0;i<count;i++){
  const p=table+i*56,e=profile.sections[i];
  for(const [at,key] of [[0,'flags'],[4,'va'],[8,'virtual'],[12,'offset'],[16,'length']])if(u(p+at)!==e[key])throw Error('Unsupported Xbox section layout');
  if(await sha256(b.subarray(e.offset,e.offset+e.length))!==e.sha256)throw Error('Unsupported loaded game code/data revision (or modified executable). Use the compatible Xbox revision.');
 }
 transform((s,l,row)=>{
  if(t.plusRecords.includes(row)&&!s.startsWith('TEMP '))s=s.replaceAll('START',(row===0||row===110)?'+ / A':'+');
  if(l===0&&(row===0||row===110))s='PRESS + / A';
  if(s.includes('Xbox')){for(const [lang,r,a,c] of t.platformRules)if(l===lang&&(r===-1||r===row))s=s.replaceAll(a,c);s=s.replaceAll('Xbox','Nintendo Switch');}
  return s;
 });
 return b;
}
export function prepareFont(input,art){
 const b=new Uint8Array(input),v=new DataView(b.buffer,b.byteOffset,b.byteLength);
 const u=p=>{requireRange(b,p,4,'font header');return v.getUint32(p,true);};
 if(decode(b.subarray(0,4))!=='XMF1')throw Error('Unsupported font container');
 const count=u(12),tx=56+u(36),ids=tx+u(40),pixels=ids+4+count*8;
 if(count>4096||decode(b.subarray(tx,tx+4))!=='TXMF'||decode(b.subarray(pixels,pixels+4))!=='FXMF')throw Error('Invalid font texture table');
 const names={BUTX:'A',BUTC:'B',BUTS:'X',BUTT:'Y',DPAD:'DPAD'},seen=new Set();
 for(let i=0;i<count;i++){
  const entry=tx+4+i*16;requireRange(b,entry,16,'font record');const tag=decode(b.subarray(entry+12,entry+16)),letter=names[tag];if(!letter)continue;
  if(seen.has(letter))throw Error('Duplicate font prompt');const header=tx+u(entry+4),fmt=u(header+12),at=pixels+u(header+4);
  if(((fmt>>8)&255)!==15||((fmt>>16)&15)!==3||((fmt>>20)&15)!==5||((fmt>>24)&15)!==5)throw Error('Unsupported font prompt dimensions or format');
  requireRange(b,at,1344,'font pixels');const dds=art[letter];if(!dds||dds.length!==1472||decode(dds.subarray(0,4))!=='DDS '||decode(dds.subarray(84,88))!=='DXT5')throw Error('Missing or damaged public button artwork');
  const dv=new DataView(dds.buffer,dds.byteOffset,dds.byteLength);if(dv.getUint32(12,true)!==32||dv.getUint32(16,true)!==32||dv.getUint32(28,true)!==3)throw Error('Unsupported prompt dimensions or mip count');
  b.set(dds.subarray(128),at);seen.add(letter);
 }
 if(seen.size!==5)throw Error('Required button prompts missing from font');return b;
}
export async function prepareInstallation(index,{mode,manifest,profile,variants,art,runtime,config,codec,onProgress=()=>{}}){
 if(!['full','update'].includes(mode))throw Error('Unknown installation mode');
 const preserveUserFiles=mode==='update'&&[...index.keys()].some(k=>!k.includes('/')&&k.endsWith('.nro'));
 const entries=new Map(),prefix='switch/wotw_nx/';
 const put=(name,data)=>{safePath(name);entries.set(prefix+name,data instanceof Blob?data:new Blob([data]));};
 const xbe=index.get('default.xbe');if(!xbe)throw Error('Missing default.xbe');
 const xbeBytes=new Uint8Array(await xbe.file.arrayBuffer());
 // Already prepared v1 executables are accepted only when this exact output is verified.
 let prepared;
 if(profile.preparedSha&&await sha256(xbeBytes)===profile.preparedSha)prepared=xbeBytes;
 else prepared=await prepareXbe(xbeBytes,profile);
 put('default.xbe',prepared);
 let n=0;const kitchen=index.get('gfx/kitchen/objects.xmf');
 if(!kitchen)throw Error('Missing Kitchen compatibility resource');let kitchenBytes;
 for(const e of manifest.files){
  const row=index.get(e.path.toLowerCase());if(!row){if(/(^|\/)vssver\.scc$/i.test(e.path)){onProgress(++n,manifest.files.length,'Preparing game assets');continue;}throw Error('Missing '+e.path);}let blob=row.file;
  if(e.path.toLowerCase()==='gfx/sfx/font.xmf')blob=new Blob([prepareFont(new Uint8Array(await blob.arrayBuffer()),art)]);
  else if(variants.files.some(v=>v.path.toLowerCase()===e.path.toLowerCase())){
   const bytes=new Uint8Array(await blob.arrayBuffer());codec.inspect(bytes);
   if(await sha256(bytes)!==e.sha256){kitchenBytes||=new Uint8Array(await kitchen.file.arrayBuffer());blob=new Blob([codec.normalize(bytes,kitchenBytes)]);}
  }
  if(/\.(xmf|xbd)$/i.test(e.path))await checkXmf(blob,/\.xbd$/i.test(e.path));
  put('game/'+e.path,blob);onProgress(++n,manifest.files.length,'Preparing game assets');
 }
 // Preserve every non-launcher user file on update, including four profiles,
 // legacy saves, adaptive models, settings and original backups. No SD writes.
 if(preserveUserFiles)for(const [key,row] of index){
  if(/\.nro$/i.test(key)){if(key.includes('/'))put(row.path+'.bak',row.file);continue;}
  if(key==='default.xbe'||/^(gfx|audmusic|audsoundfx)\//i.test(key)||row.aliasOf)continue;
  if(!entries.has(prefix+row.path))put(row.path,row.file);
 }
 if(preserveUserFiles){
  const runtimeHash=await sha256(await runtime.arrayBuffer());
  for(const [key,row] of index)if(!key.includes('/')&&key.endsWith('.nro')){
   const oldHash=await sha256(await row.file.arrayBuffer());if(oldHash===runtimeHash)continue;
   const backup='.wotw-update-backup/pre-v1-'+oldHash.slice(0,12)+'/';
   put(backup+row.path+'.bak',row.file);put(backup+'default.xbe',xbe.file);put(backup+'FONT.xmf',index.get('gfx/sfx/font.xmf').file);
  }
  put('UPGRADE.txt',new TextEncoder().encode('WOTW-NX 1.0.0 update\nYour selected source files were not changed. Saves, profiles and settings were copied unchanged.\nOld launchers and matching executable/font are retained under .wotw-update-backup.\nAfter verifying this update, rename any other old .nro in the original SD folder to .nro.bak to avoid duplicate Homebrew Menu entries. Do not delete game data or saves.\n'));
 }
 if(mode==='update'&&!preserveUserFiles)put('UPGRADE.txt',new TextEncoder().encode('WOTW-NX 1.0.0 update from original Xbox files\nBack up your complete current installation first. Copy this ZIP over the existing switch/wotw_nx folder, replacing matching game files. Do not delete or empty that folder first.\nThis package contains the updated runtime, prepared executable and game assets. It deliberately contains no wotw.ini, control settings, saves, profiles, achievements or learned models; existing user data stays in place on your SD card.\nA disc image does not contain your Switch saves. To migrate user data from a differently named installation folder, select that existing installation in Update mode instead. This package cannot back up files it was not given.\n'));
 if(mode==='full')put('wotw.ini',config);
 put('wotw_nx.nro',runtime);
 return entries;
}
