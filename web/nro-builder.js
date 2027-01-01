// ELF-to-NRO layout follows switchbrew/switch-tools, Copyright 2017 plutoo.
// ISC permission and disclaimer: see licenses/switch-tools-ISC.txt.
// This builds the final NRO from compiled ARM64 code; it is not a C++ compiler.
const LIMIT=256*1024*1024, page=n=>Math.ceil(n/4096)*4096;
const text=(b,p,n)=>new TextDecoder().decode(b.subarray(p,p+n)).split('\0')[0];
export function buildNro(elf,nacp,icon,{version,publisher,onProgress=()=>{}}={}){
 if(!(elf instanceof Uint8Array)||elf.length<64||elf.length>LIMIT)throw Error('Incomplete or excessive ELF input');
 const v=new DataView(elf.buffer,elf.byteOffset,elf.byteLength);
 const range=(p,n,what)=>{if(!Number.isSafeInteger(p)||!Number.isSafeInteger(n)||p<0||n<0||p>elf.length-n)throw Error('Invalid ELF '+what+' range');};
 const u64=p=>{range(p,8,'field');const n=Number(v.getBigUint64(p,true));if(!Number.isSafeInteger(n)||n>0xffffffff)throw Error('ELF field exceeds supported Switch range');return n;};
 if(text(elf,1,3)!=='ELF'||elf[0]!==127||elf[4]!==2||elf[5]!==1||elf[6]!==1)throw Error('Expected little-endian ELF64');
 if(v.getUint16(16,true)!==3||v.getUint16(18,true)!==183||v.getUint32(20,true)!==1||u64(24)!==0||v.getUint16(52,true)!==64)throw Error('Expected position-independent AArch64 Switch ELF');
 const ph=u64(32),sh=u64(40),pn=v.getUint16(56,true),sn=v.getUint16(60,true);
 if(ph<64||v.getUint16(54,true)!==56||pn<3||pn>128)throw Error('Invalid ELF program header table');
 range(ph,pn*56,'program headers');
 if(sh<64||v.getUint16(58,true)!==64||!sn||sn>8192)throw Error('Invalid ELF section header table');
 range(sh,sn*64,'section headers');
 const segments=[];
 for(let i=0;i<pn;i++){
  const p=ph+i*56;if(v.getUint32(p,true)!==1)continue;
  const s={flags:v.getUint32(p+4,true),offset:u64(p+8),address:u64(p+16),size:u64(p+32),memory:u64(p+40),alignment:u64(p+48)};
  if(!s.size||s.size>s.memory||s.memory>LIMIT||s.alignment<4096||(s.alignment&(s.alignment-1))||s.offset%s.alignment!==s.address%s.alignment)throw Error('Invalid ELF load segment');
  range(s.offset,s.size,'load segment');segments.push(s);
 }
 if(segments.length!==3||segments.some((s,i)=>s.flags!==[5,4,6][i]))throw Error('Expected exactly three Switch text/read-only/data segments');
 let size=0;
 for(const s of segments){if(s.address!==size)throw Error('ELF load segments overlap or are not page-contiguous');size+=page(s.size);}
 if(segments[0].size<128||size>LIMIT)throw Error('Invalid Switch executable size');
 let buildId;
 for(let i=0;i<sn;i++){
  const p=sh+i*64;if(v.getUint32(p+4,true)!==7)continue;
  const at=u64(p+24),length=u64(p+32);range(at,length,'note');let q=at;
  while(q<at+length){
   if(at+length-q<12)throw Error('Truncated ELF note');
   const names=v.getUint32(q,true),desc=v.getUint32(q+4,true),type=v.getUint32(q+8,true),name=q+12,body=name+Math.ceil(names/4)*4,end=body+Math.ceil(desc/4)*4;
   if(end>at+length||end<=q)throw Error('Invalid ELF note contents');
   if(type===3&&names===4&&text(elf,name,4)==='GNU'){
    if(!desc||desc>32||buildId)throw Error('Invalid or duplicate ELF build ID');buildId=elf.slice(body,body+desc);
   }
   q=end;
  }
 }
 if(!buildId)throw Error('Missing ELF build ID');
 if(!(nacp instanceof Uint8Array)||nacp.length!==0x4000||text(nacp,0x3060,16)!==version||text(nacp,0x200,256)!==publisher)throw Error('Invalid application version/publisher metadata');
 if(!(icon instanceof Uint8Array)||icon.length<4||icon.length>1048576||icon[0]!==255||icon[1]!==216||icon.at(-2)!==255||icon.at(-1)!==217)throw Error('Invalid application cover JPEG');
 onProgress(1,6,'ELF and application metadata validated');
 const out=new Uint8Array(size+56+icon.length+nacp.length),w=new DataView(out.buffer);
 for(let i=0;i<3;i++){const s=segments[i];out.set(elf.subarray(s.offset,s.offset+s.size),s.address);onProgress(i+2,6,['Building text segment','Building read-only segment','Building data segment'][i]);}
 out.fill(0,16,128);out.set(new TextEncoder().encode('NRO0'),16);w.setUint32(24,size,true);
 for(let i=0;i<3;i++){w.setUint32(32+i*8,segments[i].address,true);w.setUint32(36+i*8,page(segments[i].size),true);}
 w.setUint32(56,page(Math.max(0,segments[2].memory-page(segments[2].size))),true);out.set(buildId,64);
 out.set(new TextEncoder().encode('ASET'),size);
 w.setBigUint64(size+8,56n,true);w.setBigUint64(size+16,BigInt(icon.length),true);
 w.setBigUint64(size+24,BigInt(56+icon.length),true);w.setBigUint64(size+32,BigInt(nacp.length),true);
 out.set(icon,size+56);out.set(nacp,size+56+icon.length);
 onProgress(5,6,'NRO header, cover and application metadata built');return out;
}
