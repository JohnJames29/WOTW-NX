import {buildNro} from './nro-builder.js';
export async function buildRuntime(inputs,{version,publisher},onProgress=()=>{}){
 onProgress(0,6,'Validating compiled ELF');
 // Node integration tests execute the exact same builder without browser APIs.
 if(typeof Worker==='undefined'&&typeof process!=='undefined'&&process.versions?.node)return buildNro(inputs.elf,inputs.nacp,inputs.icon,{version,publisher,onProgress});
 if(typeof Worker==='undefined')throw Error('This browser does not support the local NRO build worker');
 return new Promise((resolve,reject)=>{
  const worker=new Worker(new URL('./nro-worker.js',import.meta.url),{type:'module'});
  const finish=(error,buffer)=>{clearTimeout(timer);worker.terminate();error?reject(error):resolve(new Uint8Array(buffer));};
  const timer=setTimeout(()=>finish(Error('Local NRO build timed out. No installation files were changed.')),120000);
  worker.onerror=e=>finish(Error('Local NRO build failed: '+e.message));
  worker.onmessage=({data})=>{
   if(data.type==='progress')onProgress(data.done,data.total,data.message);
   else if(data.type==='error')finish(Error(data.message));
   else if(data.type==='result')finish(null,data.buffer);
  };
  const buffers=Object.fromEntries(['elf','nacp','icon'].map(k=>[k,inputs[k].byteOffset===0&&inputs[k].byteLength===inputs[k].buffer.byteLength?inputs[k].buffer:inputs[k].slice().buffer]));
  try{worker.postMessage({...buffers,version,publisher},Object.values(buffers));}catch(e){finish(e);}
 });
}
