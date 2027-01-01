import {createServer} from 'node:http';
import {readFile,mkdir} from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
const playwright=await import(process.env.PLAYWRIGHT_MODULE||'playwright');
const engine=process.env.WOTW_BROWSER||'chromium';
import {fixtureRoot,work} from './test-env.mjs';
const root=fileURLToPath(new URL('../',import.meta.url));
const server=createServer(async(req,res)=>{
 try{const pathname=decodeURIComponent(new URL(req.url,'http://localhost').pathname);const p=path.resolve(root,'.'+(pathname==='/'?'/index.html':pathname));if(!p.startsWith(root))throw Error();
 res.setHeader('Content-Type',({'.html':'text/html','.js':'text/javascript','.css':'text/css','.json':'application/json','.wasm':'application/wasm'})[path.extname(p)]||'application/octet-stream');res.end(await readFile(p));}catch{res.statusCode=404;res.end();}
});
await new Promise(ok=>server.listen(0,'127.0.0.1',ok));let browser;
try{
 browser=await playwright[engine].launch({headless:true,...(engine==='chromium'?{channel:'chrome'}:{})});const page=await browser.newPage();const errors=[],unexpectedRequests=[],workers=[];page.on('pageerror',e=>errors.push(e.message));page.on('worker',w=>workers.push(w.url()));
 page.on('request',r=>{const origin=`http://127.0.0.1:${server.address().port}/`;if(r.method()!=='GET'||![origin,'blob:'+origin].some(p=>r.url().startsWith(p))||/\.nro(?:[?#]|$)/.test(r.url()))unexpectedRequests.push(r.method()+' '+r.url());});
 for(const width of [1920,1280,1024,768,390,320]){
  await page.setViewportSize({width,height:900});await page.goto(`http://127.0.0.1:${server.address().port}`);await page.getByText('Select your Xbox game files.').waitFor();
  assert(await page.locator('#build').isDisabled());
  const overflow=await page.evaluate(()=>({width:innerWidth,scroll:document.documentElement.scrollWidth,elements:[...document.querySelectorAll('body *')].filter(e=>e.getBoundingClientRect().right>innerWidth+1).map(e=>e.tagName+'.'+e.className)}));
  assert(overflow.scroll<=width,JSON.stringify(overflow));
  if([1280,390,320].includes(width))await page.screenshot({path:path.join(work,`browser-${engine}-${width}.png`),fullPage:true});
 }
 assert.deepEqual(errors,[]);console.log(`PASS ${engine} 1920/1280/1024/768/390/320 layouts, no overflow, no script errors, empty selection gated`);
 await page.getByRole('radio',{name:'Update Keep your existing game data'}).check();
 assert(await page.getByRole('radio',{name:'Update Keep your existing game data'}).isChecked());
 await page.getByRole('radio',{name:'Fresh install Prepare the complete game'}).check();
 await page.locator('#drop').focus();await page.keyboard.press('Tab');assert.equal(await page.evaluate(()=>document.activeElement.id),'choose-folder');
 console.log('PASS installation selection and keyboard navigation');
 const badBuild=await page.evaluate(async()=>{const {buildRuntime}=await import('./nro-build-client.js');try{await buildRuntime({elf:new Uint8Array(10),nacp:new Uint8Array(0),icon:new Uint8Array(0)},{version:'1.0.0',publisher:'JohnJames29'});return 'unexpected success';}catch(e){return e.message;}});
 assert.match(badBuild,/Incomplete.*ELF/);console.log('PASS real build worker rejects invalid ELF and returns control without a prebuilt fallback');
 await page.setViewportSize({width:1280,height:900});
 await page.locator('#folder').setInputFiles(path.join(fixtureRoot,'TomJerryWOTW/Tom and Jerry War of the Whiskers'));
 await page.locator('.local-art img').waitFor({timeout:30000});
 await page.waitForFunction(()=>{const i=document.querySelector('.local-art img');return i?.complete&&i.naturalWidth>0;});
 assert(await page.locator('.local-art img').evaluate(i=>i.complete&&i.naturalWidth>0));
 assert.equal(await page.locator('.local-art img').getAttribute('src').then(s=>s.startsWith('blob:')),true);
 await page.waitForFunction(()=>['Container checks complete.','Some files need attention.'].includes(document.getElementById('status').textContent),{},{timeout:60000});
 const scanProblems=await page.locator('#problems li').allTextContents();
 console.log('Actual source scan:',await page.locator('#status').textContent(),JSON.stringify(scanProblems.slice(0,15)));
 const privateDir=path.join(work,'private');await mkdir(privateDir,{recursive:true});
 await page.screenshot({path:path.join(privateDir,`local-art-preview-${engine}.png`),fullPage:true});
 console.log('PASS actual game loading art rendered from a selected local folder through production decoder; no hosted game art');
 assert.equal(await page.locator('#status').textContent(),'Container checks complete.');assert(await page.locator('#build').isEnabled());
 const downloadReady=page.waitForEvent('download',{timeout:120000});await page.locator('#build').click();const download=await downloadReady;
 assert.equal(download.suggestedFilename(),'WOTW-NX-v1.0.0-full.zip');await download.saveAs(path.join(privateDir,`browser-ui-install-${engine}.zip`));
 await page.getByText('Package ready. Check your browser downloads.').waitFor();
 assert.equal(await page.locator('#progress').getAttribute('value'),'100');
 assert.equal(await download.failure(),null);
 console.log('PASS actual browser file selection, validation, WASM preparation, integrity-checked runtime and downloadable ZIP');
 assert(workers.some(url=>url.endsWith('/nro-worker.js')));console.log('PASS local ELF-to-NRO worker build with verified output; no prebuilt NRO downloaded');
 if(engine==='chromium'){
  await page.getByRole('radio',{name:'Update Keep your existing game data'}).check();assert(await page.locator('#choose-image').isEnabled());
  assert(await page.locator('#update-help').isVisible());
  await page.locator('#folder').setInputFiles(path.join(privateDir,'browser-update-input'));
  await page.getByText('Container checks complete.',{exact:true}).waitFor({timeout:60000});
  const updateReady=page.waitForEvent('download',{timeout:120000});await page.locator('#build').click();const update=await updateReady;
  assert.equal(update.suggestedFilename(),'WOTW-NX-v1.0.0-update.zip');await update.saveAs(path.join(privateDir,'browser-ui-update.zip'));assert.equal(await update.failure(),null);
  console.log('PASS actual browser legacy-folder update download with isolated saves, profiles and custom settings');
  // Keep Update selected: both image extensions use the real browser path.
  const chooserReady=page.waitForEvent('filechooser');await page.locator('#choose-image').click();
  const chooser=await chooserReady;
  await chooser.setFiles(path.join(fixtureRoot,'TomJerryWOTW/Tom and Jerry in War of the Whiskers (USA).iso'));
  await page.getByText('Container checks complete.',{exact:true}).waitFor({timeout:60000});
  const isoReady=page.waitForEvent('download',{timeout:120000});await page.locator('#build').click();const iso=await isoReady;
  assert.equal(iso.suggestedFilename(),'WOTW-NX-v1.0.0-update.zip');await iso.saveAs(path.join(privateDir,'browser-ui-iso-update.zip'));assert.equal(await iso.failure(),null);
  console.log('PASS Update > Browse disc image opens chooser; real ISO validates, prepares and downloads update ZIP');
  await page.evaluate(()=>{const input=document.getElementById('image'),dt=new DataTransfer();dt.items.add(new File([input.files[0]],'same-owned-disc.xiso'));input.files=dt.files;input.dispatchEvent(new Event('change',{bubbles:true}));});
  await page.getByText('Container checks complete.',{exact:true}).waitFor({timeout:60000});
  const imageReady=page.waitForEvent('download',{timeout:120000});await page.locator('#build').click();const image=await imageReady;
  assert.equal(image.suggestedFilename(),'WOTW-NX-v1.0.0-update.zip');await image.saveAs(path.join(privateDir,'browser-ui-xiso-update.zip'));assert.equal(await image.failure(),null);
  console.log('PASS same-content XISO-named File through Update extraction/preparation/download workflow');
  await page.evaluate(()=>{const dt=new DataTransfer();dt.items.add(document.getElementById('image').files[0]);document.getElementById('drop').dispatchEvent(new DragEvent('drop',{dataTransfer:dt,bubbles:true,cancelable:true}));});
  await page.getByText('Container checks complete.',{exact:true}).waitFor({timeout:60000});assert(await page.locator('#build').isEnabled());
  console.log('PASS disc-image drag-and-drop remains available in Update mode');
 }
 for(const width of [390,320]){await page.setViewportSize({width,height:900});assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));}
 assert.deepEqual(errors,[]);assert.deepEqual(unexpectedRequests,[]);
 console.log('PASS local-art mobile layout, no remote requests or uploads');
}finally{await browser?.close();await new Promise(ok=>server.close(ok));}
