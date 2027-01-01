// Local-only input indexing. No selected game bytes are sent over the network.
export function safePath(path) {
  path=path.replaceAll('\\','/');
  if(!path || path.startsWith('/') || path.split('/').some(p=>!p||p==='.'||p==='..'||/[:*?"<>|\x00-\x1f]/.test(p)||/[. ]$/.test(p)||/^(con|prn|aux|nul|com[1-9]|lpt[1-9])(\.|$)/i.test(p))) throw Error('Unsafe input path');
  return path;
}
export function indexFolder(files) {
  const rows=files.map(file=>({path:safePath(file.webkitRelativePath||file.name),file}));
  let anchors=rows.filter(r=>/(^|\/)default\.xbe$/i.test(r.path));
  // Prepared installs may include .wotw-originals/default.xbe. Identify the
  // actual game root by its asset directories, not by a mandated folder name.
  const roots=anchors.filter(a=>{const p=a.path.slice(0,-11).toLowerCase();return rows.some(r=>r.path.toLowerCase().startsWith(p+'gfx/')||r.path.toLowerCase().startsWith(p+'game/gfx/'));});
  if(roots.length){const depth=Math.min(...roots.map(r=>r.path.split('/').length));anchors=roots.filter(r=>r.path.split('/').length===depth);}
  if(anchors.length!==1)throw Error(anchors.length?'Select one game installation at a time.':'Choose the Xbox game folder containing default.xbe.');
  const prefix=anchors[0].path.slice(0,-11), out=new Map();
  for(const row of rows){
    if(!row.path.startsWith(prefix))continue;
    let path=row.path.slice(prefix.length);if(/^game\//i.test(path))path=path.slice(5);
    const key=path.toLowerCase();
    if(out.has(key))throw Error('Duplicate game path: '+path);
    out.set(key,{path,file:row.file});
  }
  return out;
}
export async function indexDisc(blob) {
  const read=async(at,n)=>{
    if(!Number.isSafeInteger(at)||!Number.isSafeInteger(n)||at<0||n<0||at+n>blob.size)throw Error('Incomplete disc image');
    return new Uint8Array(await blob.slice(at,at+n).arrayBuffer());
  };
  const magic='MICROSOFT*XBOX*MEDIA';let base,head;
  for(const b of [0,0x2080000,0xfd90000,0x18300000]){
    if(b+0x10800>blob.size)continue;
    const h=await read(b+0x10000,2048);
    if(new TextDecoder().decode(h.slice(0,20))===magic&&new TextDecoder().decode(h.slice(0x7ec))===magic){base=b;head=h;break;}
  }
  if(base===undefined)throw Error('No Xbox filesystem found. Select an extracted Xbox folder or a compatible ISO/XISO.');
  const out=new Map(), visited=new Set();let dirBytes=0;
  async function walk(sector,size,prefix,depth){
    if(!size)return; // Empty Xbox directories are valid; required files are checked separately.
    if(depth>32||size>64*1024*1024||(dirBytes+=size)>64*1024*1024)throw Error('Invalid disc directory');
    const identity=sector+':'+size;if(visited.has(identity))throw Error('Cyclic disc directories');visited.add(identity);
    const bytes=await read(base+sector*2048,size),v=new DataView(bytes.buffer),children=[];
    // Match the proven Windows extractor: scan aligned directory records. Retail
    // images can contain valid entries unreachable through optional tree links.
    for(let at=0;at+14<=size;){
      const start=v.getUint32(at+4,true),length=v.getUint32(at+8,true),n=bytes[at+13];
      if((v.getUint32(at,true)===0xffffffff&&start===0xffffffff)||!n){at=(Math.floor(at/2048)+1)*2048;continue;}
      if(at+14+n>size)throw Error('Invalid directory name');
      const name=new TextDecoder('windows-1252').decode(bytes.slice(at+14,at+14+n));
      if(/[\\/:*?"<>|\x00-\x1f]/.test(name)||/[. ]$/.test(name))throw Error('Unsafe disc filename');
      const path=safePath(prefix+name),offset=base+start*2048;
      if(offset+length>blob.size)throw Error('Truncated game file: '+path);
      if(bytes[at+12]&16)children.push([start,length,path+'/']);
      else{
        const key=path.toLowerCase();if(out.has(key)||out.size>=100000)throw Error('Duplicate or excessive disc entries');
        out.set(key,{path,file:blob.slice(offset,offset+length)});
      }
      at+=Math.ceil((14+n)/4)*4;
    }
    for(const [start,length,path] of children)await walk(start,length,path,depth+1);
  }
  const v=new DataView(head.buffer);await walk(v.getUint32(20,true),v.getUint32(24,true),'',0);return out;
}
export async function checkXmf(blob,animation=false) {
  if(blob.size<48)throw Error('Incomplete XMF header');
  const h=new Uint8Array(await blob.slice(0,52).arrayBuffer()),v=new DataView(h.buffer),str=b=>new TextDecoder().decode(b);
  if(!['XMF1','XMF3'].includes(str(h.slice(0,4))))throw Error('Unsupported XMF version');
  let end=48;
  // XMF3 levels have a length-prefixed scene block before IXMF. Verified on all
  // thirteen supplied scene containers; object-only XMF1 files have no prefix.
  if(h[3]===51){if(h.length<52)throw Error('Incomplete XMF3 header');end=52+v.getUint32(48,true);if(end>blob.size)throw Error('Incomplete XMF3 scene block');}
  for(const [field,tag] of [[28,'IXMF'],[32,'OXMF'],[36,'RXMF'],[40,'TXMF'],[24,'IDSF'],[44,'FXMF']]){
    const length=field===24&&v.getUint32(20,true)===0xabcd?0:v.getUint32(field,true);
    if(!length&&tag==='IDSF')continue;
    if(length<4||end+length>blob.size||str(new Uint8Array(await blob.slice(end,end+4).arrayBuffer()))!==tag)throw Error('Damaged XMF section: '+tag);
    end+=length;
  }
  if(animation){
    const header=new Uint8Array(await blob.slice(end,end+20).arrayBuffer());
    if(header.length<20||str(header.subarray(0,4))!=='CXBD'||str(header.subarray(16,20))!=='JXBD')throw Error('Incomplete or unsupported XBD animation header');
    const a=new DataView(header.buffer),joints=a.getUint32(8,true),streams=a.getUint32(12,true);
    if(joints<4||streams<4||end+16+joints+streams>blob.size||str(new Uint8Array(await blob.slice(end+16+joints,end+20+joints).arrayBuffer()))!=='SXBD')throw Error('Incomplete XBD animation sections');
  }else if(end!==blob.size)throw Error('XMF length mismatch');
}
export async function validateFiles(index,manifest,onProgress=()=>{}) {
  const errors=[],warnings=[];let done=0,optionalMissing=0;
  for(const expected of manifest.files){
    const optional=/(^|\/)vssver\.scc$/i.test(expected.path);
    let entry=index.get(expected.path.toLowerCase());
    if(!entry&&expected.sha256&&!optional){
      // Repair missing names only when another selected file is exactly the
      // required resource. Existing files need not match a checksum whitelist.
      for(const candidate of index.values()){
        if(candidate.file.size!==expected.bytes)continue;
        const digest=await crypto.subtle.digest('SHA-256',await candidate.file.arrayBuffer());
        const hex=[...new Uint8Array(digest)].map(v=>v.toString(16).padStart(2,'0')).join('');
        if(hex!==expected.sha256)continue;
        entry={path:expected.path,file:candidate.file,aliasOf:candidate.path};index.set(expected.path.toLowerCase(),entry);
        warnings.push('Verified equivalent resource: '+candidate.path+' → '+expected.path);break;
      }
    }
    if(!entry){if(optional)++optionalMissing;else errors.push('Missing '+expected.path);onProgress(++done,manifest.files.length);continue;}
    try{
      if(/\.(xmf|xbd)$/i.test(entry.path))await checkXmf(entry.file,/\.xbd$/i.test(entry.path));
      else if(/\.xad$/i.test(entry.path)){
        const h=new Uint8Array(await entry.file.slice(0,16).arrayBuffer());if(h.length<16)throw Error('Incomplete XAD header');
        const signature=new TextDecoder().decode(h.subarray(1,4));
        if(!((h[0]===3&&signature==='DAX')||(h[0]===2&&signature==='DAB')))throw Error('Unsupported XAD version or signature');
        if(new DataView(h.buffer).getUint32(12,true)+16!==entry.file.size)throw Error('Incomplete or damaged XAD payload');
      }else{
        const minimum=/\.xmb$/i.test(entry.path)?72:/\.xbk$/i.test(entry.path)?36:/\.xmh$/i.test(entry.path)?40:/\.xbh$/i.test(entry.path)?32:4;
        if(entry.file.size<minimum)throw Error('Incomplete asset or audio block');
        if(!optional&&entry.file.size!==expected.bytes)warnings.push('Different opaque asset size; verify its source if playback differs: '+expected.path);
      }
    }
    catch(e){errors.push(expected.path+': '+e.message);}
    onProgress(++done,manifest.files.length);
  }
  if(optionalMissing)warnings.push(`${optionalMissing} optional source-control metadata files absent; game assets are unaffected.`);
  const xbe=index.get('default.xbe');
  if(!xbe)errors.push('Missing default.xbe');
  else if(new TextDecoder().decode(await xbe.file.slice(0,4).arrayBuffer())!=='XBEH')errors.push('Incorrect platform: expected an Xbox executable');
  warnings.push('Executable compatibility and arena conversion are verified during package preparation.');
  return {errors,warnings,containerChecksPassed:errors.length===0};
}
