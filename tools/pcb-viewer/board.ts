// SPDX-License-Identifier: GPL-3.0-only
// ECG12 project entry, using the public embedding API of EasyEDA Viewer.
import {createViewer} from 'eda-engine';
import './board.css';
const q=new URL(location.href).searchParams;
const host=document.getElementById('pcb')!;
const phone=matchMedia('(max-width: 760px)');
const selected=cfg.boards.find(b=>b.id===q.get('pcb'))||cfg.boards[0];
const repo='https://github.com/654669554/'+cfg.repo;
const mode=['top','bottom','all'].includes(q.get('layer'))?q.get('layer'):'top';
host.innerHTML=`<header><a class="home" href="${repo}">${cfg.title}</a>
 <nav aria-label="PCB">${cfg.boards.map(b=>`<a href="?pcb=${b.id}" data-doc="${b.id}">${b.label}</a>`).join('')}</nav>
 <nav aria-label="图层"><button data-side="top">顶层</button><button data-side="bottom">底层</button><button data-side="all">叠层</button></nav>
 <div class="tools"><button id="fit">适合窗口</button><button id="docs" aria-pressed="false">图纸</button><button id="layers" aria-pressed="false">图层与属性</button></div>
 <a class="repo" href="${repo}/blob/main/${cfg.file}" target="_blank" rel="noopener">工程源文件 ↗</a>
</header><main id="app"></main><div id="busy">正在打开 ${selected.label}…</div>`;
const $=(s:string)=>host.querySelector(s) as HTMLElement;
const spin=$('#busy');
const embedded=document.getElementById('native')!;
const data=Uint8Array.from(atob(embedded.textContent!.trim()),c=>c.charCodeAt(0));
embedded.remove();
let current=selected.id, side=mode, opening=true, left=false, right=false, alive=true;
const viewer=createViewer($('#app'),{
 lang:'zh',theme:'dark',docTypes:['SCH_PAGE','PCB'],
 chrome:{open:false,logo:false,left:false,right:false,status:false,toolbar:false,annotations:false,components:true},
 onLoaded(project){
   const map=project.openables;
   const target=[...map].find(([id,n])=>n.docType==='PCB'&&n.title===selected.name);
   if(target){
     const entries=[...map];map.clear();map.set(...target);
     entries.forEach(([k,v])=>map.set(k,v));
   }
 },
 onError(err){fail(err)}
});
function fail(error:any) {
  alive=false;spin.hidden=false;spin.textContent='工程未能打开，请从「工程源文件」下载原件。';
  host.dataset.state='error';console.error(error);
}
function refresh() {
  host.querySelectorAll('[data-side]').forEach(b=>{
    b.setAttribute('aria-pressed',String((b as HTMLElement).dataset.side===side && !!current));
    (b as HTMLButtonElement).disabled=!current;
  });
  host.querySelectorAll('[data-doc]').forEach(b=>b.setAttribute('aria-current',String((b as HTMLElement).dataset.doc===current)));
  host.dataset.pcb=current||'schematic';host.dataset.layer=side;
  const chosen=cfg.boards.find(b=>b.id===current);
  if(chosen)document.title=chosen.label+' · '+cfg.title+' · yanyann';
}
const frame=()=>new Promise<void>(resolve=>requestAnimationFrame(()=>resolve()));
function switchSide(next:string) {
  if(!current)return;
  const layers=viewer.listLayers();
  const visible=new Set(next==='top'?['1','3','11','12','47']:['2','4','11','12','47']);
  const active=layers.filter(l=>l.count>0);
  const show=active.filter(l=>next==='all'||visible.has(l.id)||l.id==='multi'||l.id==='through');
  if(show.length){
    viewer.setLayerVisible(active.map(l=>l.id),false);
    viewer.setLayerVisible(show.map(l=>l.id),true);
  }
  side=next;
  refresh();
  if(['https:','http:'].includes(location.protocol)){
    const url=new URL(location.href);url.searchParams.set('pcb',current);
    if(next==='top')url.searchParams.delete('layer');else url.searchParams.set('layer',side);
    history.replaceState(null,'',url);
  }
}
function drawer(a:boolean,b:boolean){
  left=a;right=b;
  viewer.setChrome({left,right});
  $('#docs').setAttribute('aria-pressed',String(left));$('#layers').setAttribute('aria-pressed',String(right));
  host.dataset.drawer=left?'docs':right?'layers':'';
  requestAnimationFrame(()=>viewer.fit());
}
async function focus(board:any) {
  const doc=viewer.listDocuments().find(d=>d.docType==='PCB'&&d.title===board.name);
  if(!doc)throw Error('PCB missing '+board.name);
  opening=true;
  if(viewer.annotations.getContext().currentDocument?.nodeId!==doc.nodeId){
    if(!viewer.open(doc.nodeId))throw Error('Could not open '+board.name);
  }
  const until=performance.now()+18000;
  while(viewer.annotations.getContext().currentDocument?.nodeId!==doc.nodeId||!viewer.listLayers().length){
    if(performance.now()>until)throw Error('Timed out opening '+board.name);
    await frame();
  }
  await frame();await frame();
  current=board.id;
  switchSide(side);viewer.fit();await frame();await frame();
  if(!alive)return;
  spin.hidden=true;opening=false;host.dataset.state='ready';
}
async function boot() {
  await viewer.loadMap(new Map([[cfg.file.split('/').pop(),data]]));
  if(!alive)return;
  await focus(selected);
  $('#fit').onclick=()=>viewer.fit();
  $('#docs').onclick=()=>drawer(!left,false);
  $('#layers').onclick=()=>drawer(false,!right);
  host.querySelectorAll<HTMLButtonElement>('[data-side]').forEach(el=>el.onclick=()=>{if(!opening)switchSide(el.dataset.side!)});
  host.querySelectorAll<HTMLAnchorElement>('[data-doc]').forEach(el=>el.onclick=ev=>{
    if(ev.ctrlKey||ev.metaKey||ev.shiftKey||ev.altKey)return;
    ev.preventDefault();if(opening)return;
    drawer(false,false);
    focus(cfg.boards.find(b=>b.id===el.dataset.doc)).catch(fail);
  });
  $('.ev-shell').addEventListener('click',ev=>{
    if(opening)return;
    const check=()=>{
      if(opening)return;
      const curr=viewer.annotations.getContext().currentDocument;
      const board=cfg.boards.find(b=>b.name===curr?.title);
      if(!curr)return;
      if(current!==(board?.id||'')){
        current=board?.id||'';
        if(phone.matches)drawer(false,false);
        if(current)switchSide(side);else refresh();
      }
    };
    setTimeout(check,130);setTimeout(check,600);
  });
  const fit=()=>{if(!opening&&alive)viewer.fit()};
  window.addEventListener('resize',fit);
  // Read-only diagnostics for verifying the delivered file against the CAD original.
  Object.defineProperty(window,'pcbInfo',{value:()=>({id:current,hash:cfg.hash,docs:viewer.listDocuments(),layers:viewer.listLayers(),primitives:viewer.listPrimitives(),active:viewer.annotations.getContext().currentDocument?.title})});
}
boot().catch(fail);
