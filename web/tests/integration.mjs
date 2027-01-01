import {readFile,writeFile,readdir} from 'node:fs/promises';
import {openAsBlob} from 'node:fs';
import {fileURLToPath} from 'node:url';
import path from 'node:path';
import assert from 'node:assert/strict';
import {indexFolder,indexDisc,validateFiles} from '../core.js';
import {prepareInstallation,prepareXbe,prepareFont,sha256} from '../prepare.js';
import {loadPayload} from '../payload.js';
import {assetCodec} from '../codec.js';
import {ZipBuilder,crc32Blob} from '../zip.js';
import {fixtureRoot as root,work,web} from './test-env.mjs';
const json=async name=>JSON.parse(await readFile(path.join(web,name)));
const [manifest,profile,variants,release]=await Promise.all(['game-files.json','compatibility.json','arena-variants.json','release.json'].map(json));
const fetcher=async p=>new Response(await readFile(path.join(web,p)));
const payload=await loadPayload(release,fetcher);
const codec=await assetCodec({wasmBinary:new Uint8Array(await readFile(path.join(web,'xmf-codec.wasm')))});
const index=await indexDisc(await openAsBlob(path.join(root,'TomJerryWOTW/Tom and Jerry in War of the Whiskers (USA).iso')));
assert.deepEqual((await validateFiles(index,manifest)).errors,[]);
const entries=await prepareInstallation(index,{mode:'full',manifest,profile,variants,...payload,codec});
const prefix='switch/wotw_nx/',legacy=path.join(work,'private/legacy-exe-install/switch/wotw_nx');
let matched=0;const differences=[];
for(const e of manifest.files){
 const blob=entries.get(prefix+'game/'+e.path);assert(blob,e.path);
 const actual=new Uint8Array(await blob.arrayBuffer()),expected=await readFile(path.join(legacy,'game',e.path));
 if(Buffer.compare(Buffer.from(actual),expected))differences.push(e.path);else matched++;
}
assert.deepEqual(differences,[]);
const original=new Uint8Array(await index.get('default.xbe').file.arrayBuffer()),prepared=new Uint8Array(await entries.get(prefix+'default.xbe').arrayBuffer());
assert.equal(await sha256(prepared),profile.preparedSha);
const oldXbe=await readFile(path.join(legacy,'default.xbe'));
const titleRanges=profile.text.titleTokens.map(([lang,row,pos])=>[profile.text.table+(lang*profile.text.records+row)*profile.text.stride,pos]);
for(let i=0;i<prepared.length;i++)if(prepared[i]!==oldXbe[i])assert(titleRanges.some(([at])=>i>=at&&i<at+255),'Unexpected executable change outside title prompt');
for(const [at,pos] of titleRanges)if(pos>=0)assert.equal(Buffer.from(prepared.slice(at+pos,at+pos+5)).toString(),'+ / A','Title and demo show + / A');
for(const row of [0,110])assert.equal(Buffer.from(prepared.slice(profile.text.table+row*profile.text.stride,profile.text.table+(row+1)*profile.text.stride)).toString().split('\0')[0],'PRESS + / A');
assert.deepEqual(await prepareXbe(prepared,profile),prepared);
const changedHeader=original.slice();changedHeader[0x110]^=1;assert.deepEqual(await prepareXbe(changedHeader,profile).then(b=>b.slice(0x178)),prepared.slice(0x178));
const broken=original.slice();broken[profile.sections.find(s=>s.length>100).offset+50]^=1;await assert.rejects(prepareXbe(broken,profile),/Unsupported loaded/);
await assert.rejects(prepareXbe(original.slice(0,200),profile),/Incomplete/);
const font=new Uint8Array(await entries.get(prefix+'game/GFX/SFX/FONT.xmf').arrayBuffer());
assert.deepEqual(prepareFont(font,payload.art),font);
const wrongArt={...payload.art,A:payload.art.A.slice()};wrongArt.A[28]=2;assert.throws(()=>prepareFont(font,wrongArt),/mip count/);
const current=[];
for(const [name,blob] of entries){const relative=name.slice(prefix.length);const f=new File([blob],path.basename(relative));Object.defineProperty(f,'webkitRelativePath',{value:'renamed-working-install/'+relative});current.push(f);}
const retained=new Map([
 ['_PROFILES/slot0/_SAVES/progress.dat',new Uint8Array([0,1,2,3,4,5])],
 ['_PROFILES/slot1/ai_model.dat',new Uint8Array([91,5,0,255])],
 ['_SAVES/original.dat',new Uint8Array([8,7,6,5])],
 ['control_style.json',new TextEncoder().encode('{"style":"ps2"}')],
 ['.wotw-originals/default.xbe',original],
 ['wotw.ini',new TextEncoder().encode('clock_boost=0\nrender_scale=100\n# custom user settings\n')]
]);
for(const [relative,data] of retained){const f=new File([data],path.basename(relative));Object.defineProperty(f,'webkitRelativePath',{value:'renamed-working-install/'+relative});
 const prior=current.findIndex(f=>f.webkitRelativePath==='renamed-working-install/'+relative);if(prior>=0)current.splice(prior,1);current.push(f);}
const updateIndex=indexFolder(current);assert.deepEqual((await validateFiles(updateIndex,manifest)).errors,[]);
const updated=await prepareInstallation(updateIndex,{mode:'update',manifest,profile,variants,...payload,codec});
for(const [name,data] of retained)assert.deepEqual(new Uint8Array(await updated.get(prefix+name).arrayBuffer()),data,name);
// Original sources contain no Switch user data. Updates from them must omit
// configuration/saves entirely, so merging into an existing install preserves it.
const sourceOnly=new Map(index);
sourceOnly.set('wotw.ini',{path:'wotw.ini',file:new Blob(['NOT USER SETTINGS'])});
sourceOnly.set('_saves/original.dat',{path:'_SAVES/original.dat',file:new Blob(['NOT USER PROGRESS'])});
const discUpdate=await prepareInstallation(sourceOnly,{mode:'update',manifest,profile,variants,...payload,codec});
assert.deepEqual([...discUpdate.keys()].sort(),[...entries.keys()].filter(p=>p!==prefix+'wotw.ini').concat(prefix+'UPGRADE.txt').sort());
for(const [name,blob] of discUpdate)if(name!==prefix+'UPGRADE.txt')assert.equal(await sha256(await blob.arrayBuffer()),await sha256(await entries.get(name).arrayBuffer()),name);
const merged=new Map(updated);for(const [name,blob] of discUpdate)merged.set(name,blob);
for(const [name,data] of retained){assert(!discUpdate.has(prefix+name),name);assert.deepEqual(new Uint8Array(await merged.get(prefix+name).arrayBuffer()),data,name);}
assert.match(await discUpdate.get(prefix+'UPGRADE.txt').text(),/Do not delete or empty that folder first/);
assert.equal([...updated.keys()].filter(p=>p.endsWith('.nro')).length,1);
assert.equal(await sha256(await updated.get(prefix+'wotw_nx.nro').arrayBuffer()),release.runtime.sha256);
assert.equal(payload.build.method,'elf-to-nro');assert.equal(payload.build.fullSourceCompiled,false);
const legacyFiles=[];
async function visit(dir,relative=''){
 for(const e of await readdir(dir,{withFileTypes:true})){const name=relative+e.name;
  if(e.isDirectory())await visit(path.join(dir,e.name),name+'/');else{
   const f=new File([await openAsBlob(path.join(dir,e.name))],e.name);Object.defineProperty(f,'webkitRelativePath',{value:'old-install/'+name});legacyFiles.push(f);
  }
 }
}
await visit(legacy);const legacyIndex=indexFolder(legacyFiles);
const legacyUpdate=await prepareInstallation(legacyIndex,{mode:'update',manifest,profile,variants,...payload,codec});
const backup=[...legacyUpdate.keys()].find(p=>p.includes('.wotw-update-backup/')&&p.endsWith('.nro.bak'));assert(backup);
assert.deepEqual(Buffer.from(await legacyUpdate.get(backup).arrayBuffer()),await readFile(path.join(legacy,'wotw_nx.nro')));
const backupPrefix=backup.slice(0,backup.lastIndexOf('/')+1);
for(const [file,source] of [['default.xbe','default.xbe'],['FONT.xmf','game/GFX/SFX/FONT.xmf']])assert.deepEqual(Buffer.from(await legacyUpdate.get(backupPrefix+file).arrayBuffer()),await readFile(path.join(legacy,source)));
const zip=new ZipBuilder();for(const [name,blob] of entries)zip.add(name,blob,await crc32Blob(blob));
const output=path.join(work,'private/browser-install.zip');await writeFile(output,new Uint8Array(await zip.finish().arrayBuffer()));
const invalid={...release,files:release.files.map(f=>f.name==='elf'?{...f,sha256:'0'.repeat(64)}:f)};
await assert.rejects(loadPayload(invalid,fetcher),/Damaged release component/);
await assert.rejects(loadPayload({...release,runtime:{...release.runtime,sha256:'0'.repeat(64)}},fetcher),/Browser-built NRO does not match/);
const mutated=new Map(index);mutated.set('gfx/banquet/objects.xmf',{path:'GFX/BANQUET/OBJECTS.xmf',file:new Blob([new Uint8Array(100)])});
await assert.rejects(prepareInstallation(mutated,{mode:'full',manifest,profile,variants,...payload,codec}));
const report={passed:true,inventoryFiles:manifest.files.length,requiredGameFiles:manifest.files.filter(f=>!/(^|\/)vssver\.scc$/i.test(f.path)).length,assetsByteIdenticalToActualEXE:matched,intendedAssetChanges:differences,
 xbeSha256:await sha256(prepared),fontSha256:await sha256(font),runtimeSha256:release.runtime.sha256,browserRuntimeBuild:payload.build,
 retainedUpdateRecords:retained.size,discUpdateAssetsMatchFresh:true,discUpdateExcludesUserFiles:true,discUpdateOverlayPreservesRecords:retained.size,backupExecutableRootSelection:true,oneUnifiedNro:true,actualLegacyRuntimeExecutableAndFontBackedUp:true,
 headerMetadataVariantAccepted:true,modifiedLoadedCodeRejected:true,truncatedExecutableRejected:true,corruptAssetRejected:true,damagedPayloadRejected:true,
 outputZip:output,physicalConsoleTested:false};
await writeFile(path.join(work,'web-integration-report.json'),JSON.stringify(report,null,2));
console.log(`PASS full installation: ${matched}/${manifest.files.length} assets byte-identical to actual EXE; original WOTW-NX prompt artwork preserved`);
console.log(`PASS update: ${retained.size} save/profile/settings/backup records unchanged; one NRO; corruption and payload faults rejected`);
console.log(`PASS disc/original-folder update: all game files match fresh preparation; user files omitted; overlay preserves ${retained.size} user records`);
