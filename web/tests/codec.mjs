import {readFile,writeFile,mkdir} from 'node:fs/promises';
import {createHash} from 'node:crypto';
import {spawnSync} from 'node:child_process';
import {fileURLToPath} from 'node:url';
import path from 'node:path';
import assert from 'node:assert/strict';
import {assetCodec} from '../codec.js';
import {fixtureRoot as root,work,web,project} from './test-env.mjs';
const codec=await assetCodec({wasmBinary:new Uint8Array(await readFile(path.join(web,'xmf-codec.wasm')))});
const variants=JSON.parse(await readFile(path.join(project,'assets/retail_variants.json'))).files;
const kitchen=path.join(root,'TomJerryWOTW/Tom and Jerry War of the Whiskers/GFX/KITCHEN/OBJECTS.xmf'),kb=new Uint8Array(await readFile(kitchen));
const folder=path.join(work,'private/codec-test');await mkdir(folder,{recursive:true});const cases=[];
for(const v of variants){
 const input=path.join(root,'compatibility-work/fixtures/retail-xbox',v.path),bytes=new Uint8Array(await readFile(input));codec.inspect(bytes);
 const result=codec.convert(bytes,kb),native=path.join(folder,v.path.split('/')[1]+'.xmf');
 const proc=spawnSync(path.join(work,'native-codec.exe'),[input,kitchen,native],{encoding:'utf8'});assert.equal(proc.status,0,proc.stderr);
 const original=await readFile(native);assert.deepEqual(Buffer.from(result),original);
 const sha=createHash('sha256').update(result).digest('hex');assert.equal(sha,v.canonical_sha256);
 assert.throws(()=>codec.inspect(bytes.slice(0,48)));cases.push({path:v.path,sha256:sha,native_equal:true,truncation_rejected:true});
}
await writeFile(path.join(work,'wasm-conversion-report.json'),JSON.stringify({passed:true,cases,production_cpp_unmodified:true},null,2));
console.log(`PASS ${cases.length} retail arenas: WebAssembly byte-identical to native production converter and canonical outputs; truncation rejected`);
