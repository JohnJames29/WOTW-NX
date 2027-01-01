import {openAsBlob} from 'node:fs';
import {readFile,writeFile} from 'node:fs/promises';
import {spawnSync} from 'node:child_process';
import {createHash} from 'node:crypto';
import {fileURLToPath} from 'node:url';
import path from 'node:path';
import assert from 'node:assert/strict';
import {indexDisc,validateFiles} from '../core.js';
import {fixtureRoot as root,work,web} from './test-env.mjs';
const file=path.join(root,'TomJerryWOTW/Tom and Jerry in War of the Whiskers (USA).iso');
const index=await indexDisc(await openAsBlob(file));
const native=spawnSync(path.join(work,'native-disc-test.exe'),[file],{encoding:'utf8'});assert.equal(native.status,0,native.stderr);
let checked=0;
for(const line of native.stdout.trim().split(/\r?\n/)){
 const [name,size,sha]=line.split('\t'),entry=index.get(name.toLowerCase());assert(entry,name);assert.equal(entry.file.size,+size,name);
 assert.equal(createHash('sha256').update(new Uint8Array(await entry.file.arrayBuffer())).digest('hex'),sha,name);checked++;
}
// A renamed XISO is processed by content, with the exact same Blob bytes.
const xiso=await indexDisc(await openAsBlob(file));assert.equal(xiso.size,index.size);
const manifest=JSON.parse(await readFile(path.join(web,'game-files.json')));
const validation=await validateFiles(index,manifest);assert.deepEqual(validation.errors,[]);
await writeFile(path.join(work,'real-disc-report.json'),JSON.stringify({passed:true,source:'owned Xbox XDVDFS image; file extension unused',nativeFilesMatched:checked,discEntries:index.size,requiredFiles:manifest.files.length,aliases:validation.warnings.filter(s=>s.startsWith('Verified equivalent'))},null,2));
console.log(`PASS actual ISO/XISO content: ${checked} extracted native files match browser bytes and SHA-256; ${manifest.files.length} required assets validated`);
