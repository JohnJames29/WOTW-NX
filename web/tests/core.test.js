import {test} from 'node:test';
import assert from 'node:assert/strict';
import {safePath,indexFolder,indexDisc,checkXmf,validateFiles} from '../core.js';
import {ZipBuilder,crc32Blob} from '../zip.js';
test('reject extraction paths, preserve ordinary names',()=>{
 for(const p of ['../save','a/../save','/abs','C:/save','a//b','a\0b','NUL.txt','a/CON','a/name.','a/name '])assert.throws(()=>safePath(p));
 assert.equal(safePath('GFX\\Kitchen\\objects.xmf'),'GFX/Kitchen/objects.xmf');
});

test('XBD embedded geometry plus declared animation sections; XAD versions; optional source-control metadata',async()=>{
 const b=new Uint8Array(96),v=new DataView(b.buffer),enc=new TextEncoder();b.set(enc.encode('XMF1'));
 for(const [i,o,t] of [[0,28,'IXMF'],[1,32,'OXMF'],[2,36,'RXMF'],[3,40,'TXMF'],[4,24,'IDSF'],[5,44,'FXMF']]){v.setUint32(o,4,true);b.set(enc.encode(t),48+i*4);}
 b.set(enc.encode('CXBD'),72);v.setUint32(80,4,true);v.setUint32(84,4,true);b.set(enc.encode('JXBD'),88);b.set(enc.encode('SXBD'),92);
 await checkXmf(new Blob([b]),true);await assert.rejects(checkXmf(new Blob([b.slice(0,-1)]),true));await assert.rejects(checkXmf(new Blob([b])));
 for(const version of [2,3]){
  const data=new Uint8Array(20);data[0]=version;data.set(enc.encode(version===2?'DAB':'DAX'),1);new DataView(data.buffer).setUint32(12,4,true);
  const files=new Map([['default.xbe',{file:new Blob(['XBEH'])}],['gfx/a.xad',{path:'GFX/a.xad',file:new Blob([data])}]]);
  const manifest={files:[{path:'GFX/a.xad',bytes:20},{path:'GFX/vssver.scc',bytes:10}]};
  assert((await validateFiles(files,manifest)).containerChecksPassed);
  files.set('gfx/a.xad',{path:'GFX/a.xad',file:new Blob([data.slice(0,-1)])});assert(!(await validateFiles(files,manifest)).containerChecksPassed);
 }
});
test('find game root without an arbitrary selected-folder name',()=>{
 const f=p=>({name:p.split('/').at(-1),webkitRelativePath:p});
 const m=indexFolder([f('Any name/default.xbe'),f('Any name/game/GFX/a.xmf')]);
 assert(m.has('default.xbe'));assert(m.has('gfx/a.xmf'));
 const backup=indexFolder([f('current/default.xbe'),f('current/game/GFX/a.xmf'),f('current/backup/default.xbe'),f('current/backup/game/GFX/a.xmf')]);assert(backup.has('backup/default.xbe'));
 assert.throws(()=>indexFolder([f('a/default.xbe'),f('b/default.xbe')]));
 assert.throws(()=>indexFolder([f('a/default.xbe'),f('a/GFX/a'),f('a/gfx/A')]));
});
function disc(base=0){
 const b=new Uint8Array(base+0x11800),v=new DataView(b.buffer),enc=new TextEncoder();
 b.set(enc.encode('MICROSOFT*XBOX*MEDIA'),base+0x10000);b.set(enc.encode('MICROSOFT*XBOX*MEDIA'),base+0x107ec);v.setUint32(base+0x10014,33,true);v.setUint32(base+0x10018,2048,true);
 const p=base+33*2048;v.setUint32(p+4,34,true);v.setUint32(p+8,4,true);b[p+13]=11;b.set(enc.encode('default.xbe'),p+14);b.set(enc.encode('XBEH'),base+34*2048);return b;
}
test('ISO/XISO by content; check file extents and cycles',async()=>{
 for(const b of [disc(),disc(0x2080000)]){const m=await indexDisc(new Blob([b]));assert.equal(await m.get('default.xbe').file.text(),'XBEH');}
 await assert.rejects(indexDisc(new Blob([new Uint8Array(80)])));
 const b=disc();new DataView(b.buffer).setUint16(33*2048,1,true);assert((await indexDisc(new Blob([b]))).has('default.xbe'));
 const cycle=disc();cycle[33*2048+12]=16;new DataView(cycle.buffer).setUint32(33*2048+4,33,true);new DataView(cycle.buffer).setUint32(33*2048+8,2048,true);await assert.rejects(indexDisc(new Blob([cycle])));
 const c=disc();new DataView(c.buffer).setUint32(33*2048+8,0xffffffff,true);await assert.rejects(indexDisc(new Blob([c])));
});
test('validate XMF lengths, version and section signatures without a checksum whitelist',async()=>{
 const b=new Uint8Array(72),v=new DataView(b.buffer),enc=new TextEncoder();b.set(enc.encode('XMF1'));
 for(const [i,o,t] of [[0,28,'IXMF'],[1,32,'OXMF'],[2,36,'RXMF'],[3,40,'TXMF'],[4,24,'IDSF'],[5,44,'FXMF']]){v.setUint32(o,4,true);b.set(enc.encode(t),48+i*4);}
 await checkXmf(new Blob([b]));
 const scene=new Uint8Array(76);scene.set(b.slice(0,48));scene[3]=51;scene.set(b.slice(48),52);await checkXmf(new Blob([scene]));
 new DataView(scene.buffer).setUint32(48,0xffffffff,true);await assert.rejects(checkXmf(new Blob([scene])));
 await assert.rejects(checkXmf(new Blob([b.slice(0,-1)])));b[50]=0;await assert.rejects(checkXmf(new Blob([b])));
 const r=await validateFiles(new Map(),{files:[{path:'GFX/a.xmf'}]});assert.equal(r.errors.length,2);assert(!r.containerChecksPassed);
});
test('Barnyard chunked CRC and ZIP round trip headers',async()=>{
 const data=new Blob(['123456789']);let done=0;const crc=await crc32Blob(data,n=>done+=n);assert.equal(crc,0xcbf43926);assert.equal(done,9);
 const z=new ZipBuilder();z.add('switch/wotw_nx/example',data,crc);const out=await z.finish().arrayBuffer(),v=new DataView(out);assert.equal(v.getUint32(0,true),0x04034b50);assert.equal(v.getUint32(out.byteLength-22,true),0x06054b50);
});
test('missing-name aliases require exact content; ordinary resources are not hash-whitelisted',async()=>{
 const data=new Blob(['a valid resource']);const hash=[...new Uint8Array(await crypto.subtle.digest('SHA-256',await data.arrayBuffer()))].map(b=>b.toString(16).padStart(2,'0')).join('');
 const files=new Map([['default.xbe',{path:'default.xbe',file:new Blob(['XBEH'])}],['other.bin',{path:'other.bin',file:data}]]);
 const r=await validateFiles(files,{files:[{path:'GFX/renamed.bin',bytes:data.size,sha256:hash}]});
 assert(r.containerChecksPassed);assert.equal(files.get('gfx/renamed.bin').aliasOf,'other.bin');assert.equal(r.warnings.length,2);
 const failed=await validateFiles(new Map([['default.xbe',{file:new Blob(['XBEH'])}]]),{files:[{path:'missing.bin',bytes:8,sha256:hash}]});assert(!failed.containerChecksPassed);
});
