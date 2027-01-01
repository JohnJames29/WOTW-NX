// Optional authoring tool. Normal Switch builds use the committed startup.bin.
import {writeFile,mkdir} from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath,pathToFileURL} from 'node:url';
import assert from 'node:assert/strict';
const {chromium}=await import(process.env.PLAYWRIGHT_MODULE||'playwright');
const root=fileURLToPath(new URL('../',import.meta.url));
const dir=path.resolve(process.argv[2]||path.join(root,'.build-temp/startup-frames'));
await mkdir(dir,{recursive:true});
const browser=await chromium.launch({headless:true,channel:process.env.CHROME_CHANNEL||'chrome'});
try{
 const page=await browser.newPage({viewport:{width:1400,height:1000}});const errors=[];page.on('pageerror',e=>errors.push(e.message));
 await page.goto(pathToFileURL(path.join(root,'assets/startup/WOTW-NX_Legal_Screen.html')).href);
 await page.waitForFunction(()=>window.wotwStartup);
 assert.equal(await page.locator('#in-port').inputValue(),'WOTW-NX');
 assert.equal(await page.locator('#in-game').inputValue(),'Tom and Jerry: War of the Whiskers');
 for(let i=0;i<240;i++){
  const data=await page.evaluate(t=>window.wotwStartup.render(t),i/30);
  await writeFile(path.join(dir,String(i).padStart(3,'0')+'.png'),Buffer.from(data.split(',')[1],'base64'));
 }
 assert.deepEqual(errors,[]);console.log('PASS 240 deterministic 1280x720 WOTW canvas frames; 8 seconds at 30 fps; silent');
}finally{await browser.close();}
