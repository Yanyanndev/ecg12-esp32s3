// SPDX-License-Identifier: GPL-3.0-only
// Generates a self-contained offline board viewer. Run only with a verified upstream checkout.
import { fileURLToPath, pathToFileURL } from 'node:url';
import fs from 'node:fs/promises';
import path from 'node:path';
import os from 'node:os';
import {createHash} from 'node:crypto';
import {execFileSync} from 'node:child_process';
const here=path.dirname(fileURLToPath(import.meta.url));
const root=path.resolve(here,'../..'), vendor=path.resolve(process.argv[2]||'easyeda-viewer');
const revision='6afb7258e8e46bd636240e8113a48a883f9488f8';
if(execFileSync('git',['rev-parse','HEAD'],{cwd:vendor,encoding:'utf8'}).trim()!==revision) throw Error('Expected easyeda-viewer '+revision);
const dep=p=>pathToFileURL(path.join(vendor,'node_modules',p)).href;
const {build}=await import(dep('vite/dist/node/index.js'));
const {viteSingleFile}=await import(dep('vite-plugin-singlefile/dist/esm/index.js'));
const cfg=JSON.parse(await fs.readFile(path.join(here,'board.json'),'utf8'));
const native=await fs.readFile(path.join(root,cfg.file));
const hash=createHash('sha256').update(native).digest('hex');
const docs=path.join(root,'docs');
await fs.mkdir(docs,{recursive:true});
const dir=await fs.mkdtemp(path.join(os.tmpdir(),'ecg12-view-'));
const title=cfg.title+' · PCB · yanyann';
const base=await fs.readFile(path.join(here,'board.ts'),'utf8');
const code='const cfg='+JSON.stringify({...cfg,hash})+';\n'+base;
const markup=`<!doctype html>
<html lang="zh-CN"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<title>${title}</title><meta name="referrer" content="no-referrer"><meta name="description" content="在浏览器直接查看 ${cfg.title} 的 PCB 和原理图。支持分层查看与离线浏览。">
<link rel="icon" href="data:,"><meta http-equiv="Content-Security-Policy" content="default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; img-src 'self' data: blob:; worker-src blob:; font-src data:; connect-src 'none'; base-uri 'none'; form-action 'none'">
</head><body><div id="pcb"></div><script id="native" type="application/octet-stream">${native.toString('base64')}</script>
<script type="module" src="./board.ts"></script></body></html>`;
try {
  await fs.writeFile(path.join(dir,'index.html'),markup);
  await fs.writeFile(path.join(dir,'board.ts'),code);
  await fs.copyFile(path.join(here,'board.css'),path.join(dir,'board.css'));
  const buildResult=await build({root:dir,configFile:false,publicDir:false,base:'./',resolve:{alias:{'eda-engine':path.join(vendor,'src/embed.ts').replaceAll('\\','/')}},
    logLevel:'error',define:{'import.meta.env.VITE_APP_VERSION':'"0.7.17"'},
    plugins:[viteSingleFile()],build:{write:false,target:'es2021',cssCodeSplit:false,assetsInlineLimit:50000000}});
  const html=(Array.isArray(buildResult)?buildResult[0]:buildResult).output.find(x=>x.fileName==='index.html').source;
  const notice='<!-- PCB viewer by yanyann, bundling EasyEDA Viewer 0.7.17. Custom entry, layout and embedded board. See THIRD-PARTY.txt and tools/pcb-viewer/ in the source repository. -->';
  await fs.writeFile(path.join(docs,'index.html'),html.replace('<html lang=',notice+'\n<html lang='));
  await fs.writeFile(path.join(docs,'.nojekyll'),'');
  const notices=['Board viewer bundled dependencies. The application entry point and responsive page are custom. The embedded native PCB file is covered by the hardware license in the repository. No upstream endorsement is implied.'];
  for(const [name,p] of [['EasyEDA Viewer 0.7.17 — https://github.com/easyeda/easyeda-viewer/tree/'+revision,'LICENSE'],['Leafer UI','node_modules/leafer-ui/LICENSE'],['fflate','node_modules/fflate/LICENSE'],['Lucide icons','node_modules/lucide-static/LICENSE']]){
    notices.push(name+'\n\n'+(await fs.readFile(path.join(vendor,p),'utf8')).trim());
  }
  await fs.writeFile(path.join(docs,'THIRD-PARTY.txt'),notices.join('\n\n----------------------------------------\n\n')+'\n');
  console.log(cfg.file,hash,html.length);
} finally {
  for (const f of ['index.html','board.ts','board.css']) await fs.unlink(path.join(dir,f)).catch(()=>{});
  await fs.rmdir(dir).catch(()=>{});
}
