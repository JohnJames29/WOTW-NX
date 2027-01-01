import {test} from 'node:test';
import assert from 'node:assert/strict';
import {buildNro} from '../nro-builder.js';
function fixture(){
 const elf=new Uint8Array(0x4200),v=new DataView(elf.buffer),enc=new TextEncoder();elf.set([127,69,76,70,2,1,1]);
 v.setUint16(16,3,true);v.setUint16(18,183,true);v.setUint32(20,1,true);v.setBigUint64(32,64n,true);v.setBigUint64(40,0x4000n,true);
 for(const [at,n] of [[52,64],[54,56],[56,3],[58,64],[60,2]])v.setUint16(at,n,true);
 for(let i=0;i<3;i++){const p=64+i*56;v.setUint32(p,1,true);v.setUint32(p+4,[5,4,6][i],true);
  for(const [offset,n] of [[8,(i+1)*4096],[16,i*4096],[32,128],[40,i===2?0x2123:128],[48,4096]])v.setBigUint64(p+offset,BigInt(n),true);
  for(let j=0;j<128;j++)elf[(i+1)*4096+j]=(i*128+j)%256;
 }
 const p=0x4040;v.setUint32(p+4,7,true);v.setBigUint64(p+24,0x4080n,true);v.setBigUint64(p+32,36n,true);
 v.setUint32(0x4080,4,true);v.setUint32(0x4084,20,true);v.setUint32(0x4088,3,true);elf.set(enc.encode('GNU\0'),0x408c);elf.set(Array.from({length:20},(_,i)=>i+1),0x4090);
 const nacp=new Uint8Array(0x4000);nacp.set(enc.encode('JohnJames29'),0x200);nacp.set(enc.encode('1.0.0'),0x3060);
 return {elf,nacp,icon:new Uint8Array([255,216,255,217])};
}
const options={version:'1.0.0',publisher:'JohnJames29'};
test('build real NRO/ASET layout, load segments, BSS, build ID and exact metadata',()=>{
 const {elf,nacp,icon}=fixture(),steps=[],out=buildNro(elf,nacp,icon,{...options,onProgress:n=>steps.push(n)}),v=new DataView(out.buffer);
 assert.equal(new TextDecoder().decode(out.slice(16,20)),'NRO0');assert.equal(v.getUint32(24,true),0x3000);assert.equal(v.getUint32(56,true),0x2000);
 assert.deepEqual(out.slice(0,16),elf.slice(0x1000,0x1010));assert.deepEqual([...out.slice(64,84)],Array.from({length:20},(_,i)=>i+1));
 assert.deepEqual(out.slice(0x1000,0x1080),elf.slice(0x2000,0x2080));assert.deepEqual(out.slice(0x2000,0x2080),elf.slice(0x3000,0x3080));
 assert.equal(new TextDecoder().decode(out.slice(0x3000,0x3004)),'ASET');assert.equal(v.getBigUint64(0x3018,true),60n);
 assert.deepEqual(out.slice(0x3000+56,0x3000+60),icon);assert.deepEqual(out.slice(0x3000+60),nacp);assert.deepEqual(steps,[1,2,3,4,5]);
});
test('reject malformed/truncated/overlapping/oversized/wrong-architecture ELF fields',()=>{
 const cases=[e=>e.slice(0,63),e=>{e[4]=1;},e=>{e[5]=2;},e=>{e[18]=62;},e=>{e[24]=1;},e=>{e[16]=2;},
  (e,v)=>v.setBigUint64(32,BigInt(e.length),true),(e,v)=>v.setUint16(56,65535,true),(e,v)=>v.setUint16(54,48,true),
  (e,v)=>v.setBigUint64(40,BigInt(e.length-8),true),(e,v)=>v.setUint16(58,63,true),(e,v)=>v.setUint16(60,0,true),
  (e,v)=>v.setBigUint64(72,0xffffffffffffffffn,true),(e,v)=>v.setBigUint64(96,BigInt(e.length),true),
  (e,v)=>v.setBigUint64(112,3n,true),(e,v)=>v.setBigUint64(64+56+16,0n,true),(e,v)=>v.setUint32(64+56+4,6,true),
  (e,v)=>v.setUint32(64+56,0,true),(e,v)=>v.setUint32(0x4084,0xffffffff,true),(e,v)=>v.setUint32(0x4088,0,true)];
 for(const change of cases){let {elf,nacp,icon}=fixture();elf=change(elf,new DataView(elf.buffer))||elf;assert.throws(()=>buildNro(elf,nacp,icon,options));}
});
test('reject wrong NACP version/publisher/size and invalid cover',()=>{
 for(const field of ['version','publisher','size','cover']){let {elf,nacp,icon}=fixture();if(field==='version')nacp[0x3060]=50;if(field==='publisher')nacp[0x200]=0;if(field==='size')nacp=nacp.slice(1);if(field==='cover')icon[0]=0;assert.throws(()=>buildNro(elf,nacp,icon,options));}
});
test('deterministic bounded header mutation exercise',()=>{
 let state=781;for(let i=0;i<1000;i++){const f=fixture();state=(Math.imul(state,1664525)+1013904223)>>>0;const at=state%240;f.elf[at]^=1<<(state%8);let out;try{out=buildNro(f.elf,f.nacp,f.icon,options);}catch(e){assert(e instanceof Error);}if(out)assert(out.length<32768);}
});
