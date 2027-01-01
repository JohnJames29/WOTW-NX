import {indexFolder,indexDisc,validateFiles} from './core.js';
import {prepareInstallation} from './prepare.js';
import {loadPayload} from './payload.js';
import {ZipBuilder,crc32Blob} from './zip.js';
const $=id=>document.getElementById(id);let selected=null,manifest,release,report=null,busy=false;
let previewUrl;
async function showLocalArt(index){
 const side=document.querySelector('.hero-side');side.querySelector('.local-art')?.remove();side.classList.remove('has-local-art');
 if(previewUrl){URL.revokeObjectURL(previewUrl);previewUrl=null;}
 const entry=index.get('gfx/fe/load_enb.xmf');if(!entry)return;
 try{
  const {assetCodec}=await import('./codec.js');const codec=await assetCodec();
  const image=codec.preview(new Uint8Array(await entry.file.arrayBuffer()));
  const canvas=document.createElement('canvas');canvas.width=image.width;canvas.height=image.height;
  canvas.getContext('2d').putImageData(new ImageData(new Uint8ClampedArray(image.rgba),image.width,image.height),0,0);
  const blob=await new Promise(ok=>canvas.toBlob(ok,'image/png'));if(!blob)return;
  previewUrl=URL.createObjectURL(blob);const figure=document.createElement('figure');figure.className='local-art';
  const img=document.createElement('img');img.src=previewUrl;img.alt='Original loading artwork decoded locally from your selected game files';
  const caption=document.createElement('figcaption');caption.textContent='FROM YOUR GAME FILES · LOCAL PREVIEW';
  figure.append(img,caption);side.append(figure);side.classList.add('has-local-art');
 }catch(e){console.info('Optional local artwork preview unavailable:',e.message);}
}
function state(message,stage,done,total){$('status').textContent=message;$('stage').textContent=stage;if(total)$('progress').value=100*done/total;else $('progress').removeAttribute('value');}
function problems(lines){const shown=lines.slice(0,20);if(lines.length>20)shown.push(`${lines.length-20} more issues are included in the diagnostic report.`);$('problems').replaceChildren(...shown.map(s=>{const li=document.createElement('li');li.textContent=s;return li;}));}
async function scan(files){
 if(busy)return;lock(true);report=null;$('diagnostic').disabled=true;
 try{
  state('Reading local files…','Indexing files',0,0);
  selected=files.length===1&&!files[0].webkitRelativePath?await indexDisc(files[0]):indexFolder(files);
  $('selected').textContent=`${selected.size} files selected. No files uploaded.`;
  await showLocalArt(selected);
  report=await validateFiles(selected,manifest,(n,total)=>state('Checking Xbox asset containers…',`Validation: ${n} / ${total}`,n,total));
  problems([...report.errors,...report.warnings]);
  state(report.errors.length?'Some files need attention.':'Container checks complete.',release.ready?'Preparation':'Final runtime/conversion integration pending',1,1);
  if(!release.ready)problems([...report.errors,...report.warnings,release.reason]);
  $('build').disabled=report.errors.length>0||!release.ready;
  $('diagnostic').disabled=false;
 }catch(e){report={errors:[e.message],warnings:[],containerChecksPassed:false};$('diagnostic').disabled=false;state(e.message,'Selection failed',0,1);problems([]);}finally{lock(false);}
}
function save(blob,name){const a=document.createElement('a'),url=URL.createObjectURL(blob);a.href=url;a.download=name;a.click();setTimeout(()=>URL.revokeObjectURL(url),60000);}
$('choose-folder').onclick=e=>{e.stopPropagation();$('folder').click();};$('choose-image').onclick=e=>{e.stopPropagation();$('image').click();};
$('drop').onclick=()=>$('folder').click();$('drop').onkeydown=e=>{if(e.target===$('drop')&&['Enter',' '].includes(e.key)){e.preventDefault();$('folder').click();}};
$('folder').onchange=e=>scan([...e.target.files]);$('image').onchange=e=>scan([...e.target.files]);
async function droppedFiles(data){
 const out=[];
 async function walk(entry,prefix='',depth=0){
  if(depth>32||out.length>=100000)throw Error('Excessive folder nesting or file count');
  if(entry.isFile){const file=await new Promise((ok,no)=>entry.file(ok,no));Object.defineProperty(file,'webkitRelativePath',{value:prefix+file.name});out.push(file);}
  else if(entry.isDirectory){const r=entry.createReader();for(;;){const batch=await new Promise((ok,no)=>r.readEntries(ok,no));if(!batch.length)break;for(const child of batch)await walk(child,prefix+entry.name+'/',depth+1);}}
 }
 const entries=[...data.items].map(i=>i.webkitGetAsEntry?.()).filter(Boolean);
 if(entries.some(e=>e.isDirectory)){for(const e of entries)await walk(e);return out;}return [...data.files];
}
for(const type of ['dragenter','dragover'])$('drop').addEventListener(type,e=>{e.preventDefault();$('drop').classList.add('drag');});
$('drop').ondragleave=()=>$('drop').classList.remove('drag');$('drop').ondrop=async e=>{e.preventDefault();$('drop').classList.remove('drag');if(busy)return;try{await scan(await droppedFiles(e.dataTransfer));}catch(err){state(err.message,'Selection failed',0,1);}};
$('diagnostic').onclick=()=>save(new Blob([JSON.stringify({version:release.version,mode:document.querySelector('input[name=mode]:checked').value,...report},null,2)],{type:'application/json'}),'WOTW-diagnostic.json');
function lock(on){busy=on;for(const id of ['choose-folder','choose-image','folder','image'])$(id).disabled=on;document.querySelectorAll('input[name=mode]').forEach(e=>e.disabled=on);$('build').disabled=on||!report?.containerChecksPassed||!release?.ready;}
document.querySelectorAll('input[name=mode]').forEach(r=>r.onchange=()=>{
 $('folder').value='';$('image').value='';
 selected=null;report=null;$('diagnostic').disabled=true;$('selected').textContent='No files selected. Nothing leaves your browser.';problems([]);
 document.querySelector('#drop>span').textContent=r.value==='update'?'Choose your existing installation, an extracted Xbox folder or an ISO / XISO.':'Drop an extracted Xbox folder or an ISO / XISO.';
 $('update-help').hidden=r.value!=='update';
 state(r.value==='update'?'Select your existing installation or Xbox game source.':'Select your Xbox game files.','Waiting for files',0,1);lock(false);
});
$('build').onclick=async()=>{
 if(busy||!selected||!report?.containerChecksPassed)return;lock(true);
 try{
  const payload=await loadPayload(release,fetch,(n,total)=>state('Downloading and checking build components…','Download and integrity verification',n,total),
   (n,total,message)=>state('Building wotw_nx.nro locally…',message,n,total));
  const [profile,variants]=await Promise.all(['compatibility.json','arena-variants.json'].map(async f=>{const r=await fetch(f);if(!r.ok)throw Error('Missing '+f);return r.json();}));
  const {assetCodec}=await import('./codec.js');const codec=await assetCodec();
  const entries=await prepareInstallation(selected,{mode:document.querySelector('input[name=mode]:checked').value,manifest,profile,variants,...payload,codec,
   onProgress:(n,total,message)=>state(message,`Asset preparation: ${n} / ${total}`,n,total)});
  const zip=new ZipBuilder();const total=[...entries.values()].reduce((n,b)=>n+b.size,0);let done=0;
  for(const [name,blob] of entries){const crc=await crc32Blob(blob,n=>{done+=n;state('Creating your SD-card package…',`ZIP: ${Math.round(done/1048576)} / ${Math.round(total/1048576)} MiB`,done,total);});zip.add(name,blob,crc);}
  save(zip.finish(),'WOTW-NX-v'+release.version+'-'+document.querySelector('input[name=mode]:checked').value+'.zip');
  report={...report,packagePrepared:true,outputFiles:entries.size,version:release.version,runtimeBuild:payload.build};
  state('Package ready. Check your browser downloads.','Copy the ZIP contents to your SD-card root. Keep your backup until you verify the game.',1,1);
  problems([]);
 }catch(e){report={...report,packagePrepared:false,preparationError:e.message};state(e.message,'Preparation failed. No installation files were changed.',0,1);problems(['No package was created. Your selected original files are unchanged.']);}
 finally{lock(false);}
};
lock(true);
try{const results=await Promise.all(['game-files.json','release.json'].map(async p=>{const r=await fetch(p);if(!r.ok)throw Error('Missing installer component: '+p);return r.json();}));[manifest,release]=results;state('Select your Xbox game files.','Waiting for files',0,1);lock(false);}catch(e){state(e.message,'Installer unavailable',0,1);}
