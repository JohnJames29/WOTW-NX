import {sha256} from './prepare.js';
import {safePath} from './core.js';
import {buildRuntime} from './nro-build-client.js';
export async function loadPayload(release,fetcher=fetch,onProgress=()=>{},onBuildProgress=()=>{}){
 if(!release.ready||release.version!=='1.0.0')throw Error('This installer has no validated release payload yet.');
 if(release.runtime?.buildMethod!=='elf-to-nro'||!Number.isSafeInteger(release.runtime.bytes)||release.runtime.bytes<128||!/^[0-9a-f]{64}$/.test(release.runtime.sha256))throw Error('Missing validated browser NRO build specification');
 const out={art:{}},inputs={},seen=new Set();let done=0,total=release.files.reduce((s,f)=>s+f.bytes,0);
 for(const f of release.files){
  if(seen.has(f.name)||!Number.isSafeInteger(f.bytes)||f.bytes<1||f.bytes>256*1024*1024)throw Error('Invalid or duplicate release component');seen.add(f.name);
  if(!safePath(f.path).startsWith('payload/'))throw Error('Invalid release component path');
  const response=await fetcher(f.path);if(!response.ok)throw Error('Missing release component: '+f.name);
  const chunks=[];let length=0;
  if(response.body?.getReader){
   const reader=response.body.getReader();try{for(;;){const {value,done:end}=await reader.read();if(end)break;length+=value.length;if(length>f.bytes)throw Error('Excessive release component: '+f.name);chunks.push(value);onProgress(done+length,total);}}catch(e){await reader.cancel();throw e;}finally{reader.releaseLock();}
  }else{const b=new Uint8Array(await response.arrayBuffer());chunks.push(b);length=b.length;}
  const data=new Uint8Array(length);let at=0;for(const chunk of chunks){data.set(chunk,at);at+=chunk.length;}
  if(data.length!==f.bytes||await sha256(data)!==f.sha256)throw Error('Damaged release component: '+f.name+'. Reload the complete installer.');
  if(['elf','nacp','icon'].includes(f.name))inputs[f.name]=data;
  else if(f.name==='config')out.config=new Blob([data]);
  else if(['A','B','X','Y','DPAD'].includes(f.name))out.art[f.name]=data;
  else throw Error('Unknown release component');
  done+=data.length;onProgress(done,total);
 }
 if(Object.keys(inputs).length!==3||!out.config||Object.keys(out.art).length!==5)throw Error('Incomplete release components');
 const built=await buildRuntime(inputs,release,onBuildProgress),digest=await sha256(built);
 if(built.length!==release.runtime.bytes||digest!==release.runtime.sha256)throw Error('Browser-built NRO does not match the validated release. No package was created.');
 out.runtime=new Blob([built]);out.build={method:'elf-to-nro',bytes:built.length,sha256:digest,fullSourceCompiled:false};
 onBuildProgress(6,6,'Browser-built NRO verified');return out;
}
