import {buildNro} from './nro-builder.js';
self.onmessage=({data})=>{
 try{
  const result=buildNro(new Uint8Array(data.elf),new Uint8Array(data.nacp),new Uint8Array(data.icon),{
   version:data.version,publisher:data.publisher,onProgress:(done,total,message)=>self.postMessage({type:'progress',done,total,message})
  });
  self.postMessage({type:'result',buffer:result.buffer},[result.buffer]);
 }catch(e){self.postMessage({type:'error',message:e.message});}
};
