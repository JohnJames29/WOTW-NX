import {sha256} from './prepare.js';
import {safePath} from './core.js';
export async function loadPayload(release,fetcher=fetch,onProgress=()=>{}){
 if(!release.ready||release.version!=='1.0.0')throw Error('This installer has no validated release payload yet.');
 const out={art:{}};let done=0,total=release.files.reduce((s,f)=>s+f.bytes,0);
 for(const f of release.files){
  if(!safePath(f.path).startsWith('payload/'))throw Error('Invalid release component path');
  const response=await fetcher(f.path);if(!response.ok)throw Error('Missing release component: '+f.name);
  const data=new Uint8Array(await response.arrayBuffer());
  if(data.length!==f.bytes||await sha256(data)!==f.sha256)throw Error('Damaged release component: '+f.name+'. Reload the complete installer.');
  if(f.name==='runtime'){
   const v=new DataView(data.buffer,data.byteOffset,data.byteLength),magic=p=>String.fromCharCode(...data.subarray(p,p+4));
   if(data.length<128||magic(16)!=='NRO0')throw Error('Invalid runtime header');const asset=v.getUint32(24,true);
   if(asset+56>data.length||magic(asset)!=='ASET')throw Error('Missing runtime metadata');
   const offset=Number(v.getBigUint64(asset+24,true)),nacp=asset+offset;
   if(!Number.isSafeInteger(nacp)||nacp+0x3070>data.length||new TextDecoder().decode(data.subarray(nacp+0x3060,nacp+0x3070)).split('\0')[0]!==release.version)throw Error('Runtime version does not match installer');
   out.runtime=new Blob([data]);
  }else if(f.name==='config')out.config=new Blob([data]);
  else if(['A','B','X','Y','DPAD'].includes(f.name))out.art[f.name]=data;
  else throw Error('Unknown release component');
  done+=data.length;onProgress(done,total);
 }
 if(!out.runtime||!out.config||Object.keys(out.art).length!==5)throw Error('Incomplete release components');return out;
}
