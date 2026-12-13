#pragma once
#include <pgmspace.h>

// Single-page UI with three tabs (Race / Calibration / Settings).
// Polls /api/state at 10 Hz and interpolates the clock locally.
static const char INDEX_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang="cs"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="theme-color" content="#111">
<title>RaceTrap</title>
<style>
:root{color-scheme:dark;font-family:system-ui,sans-serif;--bg:#111;--card:#1c1c1c;--card2:#262626;--acc:#6af;--ok:#3d7;--bad:#e33;--mut:#999}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:#eee;padding-bottom:calc(68px + env(safe-area-inset-bottom))}
header{display:flex;align-items:center;justify-content:space-between;padding:10px 16px;max-width:1100px;margin:auto}
h1{margin:0;font-size:18px}
#conn{font-size:13px;color:var(--mut)}
.view{display:none;max-width:1100px;margin:auto;padding:0 16px 16px}
.view.on{display:block}
button{touch-action:manipulation;font:inherit;font-size:17px;min-height:48px;padding:0 18px;border:0;border-radius:10px;background:var(--card2);color:#eee;cursor:pointer}
button.primary{background:var(--bad);color:#fff;font-weight:600}
.row{display:flex;gap:8px;flex-wrap:wrap;align-items:center;justify-content:center}
#clock{font:700 clamp(56px,17vw,150px)/1 ui-monospace,monospace;text-align:center;margin:12px 0 6px;font-variant-numeric:tabular-nums}
#status{text-align:center;font-size:18px;margin-bottom:14px}
.armed{color:#fc3}.running{color:var(--ok)}.finished{color:var(--acc)}
.chips{display:flex;gap:6px;justify-content:center;flex-wrap:wrap;margin:14px 0 4px}
.chips button{min-width:52px;padding:0 12px;font-size:16px}
.chips button.sel{background:var(--acc);color:#000;font-weight:700}
.lbl{color:var(--mut);font-size:14px;text-align:center}
table{width:100%;max-width:560px;margin:14px auto 0;border-collapse:collapse;font:16px ui-monospace,monospace}
td,th{padding:8px 6px;border-bottom:1px solid #2a2a2a;text-align:right}
th{color:var(--mut);font-weight:500}
tr.best td{color:var(--ok);font-weight:700}
.cal{display:grid;gap:14px}
.pv{position:sticky;top:0;z-index:2;background:var(--bg);padding:6px 0}
#camwrap{position:relative;aspect-ratio:4/3;background:#000;border-radius:10px;overflow:hidden;max-height:38vh;margin:auto}
#cam,#ov{position:absolute;inset:0;width:100%;height:100%;image-rendering:pixelated}
#ov{cursor:crosshair;touch-action:manipulation}
.actrow{display:flex;justify-content:space-between;font-size:14px;margin-top:8px}
#act{height:14px;background:#333;border-radius:7px;position:relative;overflow:hidden;margin-top:4px}
#actbar{height:100%;background:var(--ok);width:0;transition:width .1s}
#actth{position:absolute;top:0;bottom:0;width:3px;background:var(--bad)}
#info{color:var(--mut);font-size:13px;margin-top:6px}
.tabs2{display:flex;gap:6px;margin-bottom:8px}
.tabs2 button{flex:1;padding:0 6px;font-size:15px}
.tabs2 button.sel{background:var(--acc);color:#000;font-weight:700}
.ctl{background:var(--card);border-radius:10px;padding:10px 12px;margin-bottom:8px}
.ctl .hd{display:flex;align-items:center;gap:8px;font-weight:600}
.ctl .hd span:first-child{flex:1}
.q{min-height:30px;min-width:30px;padding:0;border-radius:50%;font-size:15px;color:var(--mut)}
.val{font:700 18px ui-monospace,monospace;color:var(--acc);white-space:nowrap}
.hint{display:none;color:var(--mut);font-size:14px;margin:6px 0 2px;line-height:1.35}
.ctl.open .hint{display:block}
.in{display:flex;align-items:center;gap:8px;margin-top:4px}
.in button{width:44px;min-height:44px;padding:0;font-size:24px;flex:none}
input[type=range]{flex:1;height:44px;margin:0;accent-color:var(--acc)}
.tip{color:var(--mut);font-size:14px;line-height:1.4;margin:4px 0 8px}
.ev{display:flex;gap:10px;background:var(--card);border-radius:10px;padding:8px;margin-bottom:8px;border-left:4px solid var(--mut)}
.ev.ok{border-color:var(--ok)}.ev.no{border-color:var(--bad)}.ev.wk{border-color:#fc3}
.th{position:relative;flex:none;width:96px;aspect-ratio:4/3;background:#000;border-radius:6px;overflow:hidden;cursor:zoom-in}
.ev.big{flex-direction:column}.ev.big .th{width:100%;cursor:zoom-out}
.th img{width:100%;height:100%;display:block;image-rendering:pixelated}
.th i{position:absolute;border:2px solid #f33;box-sizing:border-box}
.ev b{display:block;font-size:15px}.ev small{display:block;color:var(--mut);font-size:13px;line-height:1.35;margin-top:2px}
.ev .fix{color:#ddd}
#lastev{font-size:14px;margin-top:6px;min-height:1.3em}
@media (min-width:820px){
 .cal{grid-template-columns:1.15fr 1fr;align-items:start}
 .pv{top:8px}
 #camwrap{max-height:none}
}
.cards{display:grid;gap:14px;grid-template-columns:minmax(0,1fr)}
.cards>*{min-width:0}
@media (min-width:820px){.cards{grid-template-columns:minmax(0,1fr) minmax(0,1fr)}}
.card{background:var(--card);border-radius:12px;padding:14px}
.card h3{margin:0 0 6px;font-size:17px}
.frm{display:flex;flex-direction:column;gap:8px;margin-top:8px}
.frm input{width:100%;font:inherit;font-size:17px;padding:10px 12px;border-radius:8px;border:1px solid #3a3a3a;background:#141414;color:#eee;min-height:46px}
code{background:#333;padding:1px 4px;border-radius:4px}
#netst{font-size:14px;line-height:1.5;overflow-wrap:anywhere}
.msg{color:var(--acc);font-size:14px;min-height:1em}
#racer{text-align:center;font-size:22px;font-weight:700;margin-top:4px;min-height:1.2em}
#racer small{display:block;font-size:13px;color:var(--mut);font-weight:400}
#nextb{display:none;margin:12px auto 0;background:var(--acc);color:#000;font-weight:700}
#rchips button.sel{background:var(--ok);color:#000;font-weight:700}
.rlist{display:flex;flex-wrap:wrap;gap:6px;margin-top:8px}
.rlist span{display:inline-flex;align-items:center;gap:4px;background:var(--card2);border-radius:10px;padding:0 0 0 12px}
.rlist span button{min-height:40px;padding:0 12px;background:none;color:var(--mut)}
.lb{font-size:14px;margin-top:4px}.lb td,.lb th{padding:8px 4px}
.lb td:nth-child(2),.lb th:nth-child(2){text-align:left;font-family:system-ui,sans-serif;max-width:7em;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.lb tr:first-child+tr td{color:#fc3;font-weight:700}
.seg{display:flex;gap:6px;margin:10px 0}
.seg button{flex:1;font-size:15px}
.seg button.sel{background:var(--acc);color:#000;font-weight:700}
.danger{background:#3a1d1d;color:#f99}
#toast{display:none;position:fixed;left:12px;right:12px;bottom:calc(76px + env(safe-area-inset-bottom));z-index:9;background:var(--bad);color:#fff;padding:12px 14px;border-radius:10px;font-size:15px;text-align:center}
nav{position:fixed;left:0;right:0;bottom:0;display:flex;background:#181818;border-top:1px solid #2a2a2a;padding-bottom:env(safe-area-inset-bottom);z-index:5}
nav button{flex:1;border-radius:0;background:none;min-height:60px;font-size:13px;color:var(--mut);display:flex;flex-direction:column;align-items:center;justify-content:center;gap:2px}
nav button b{font-size:22px;font-weight:400}
nav button.sel{color:var(--acc)}
</style></head><body>
<header><h1>🏁 RaceTrap</h1><span id="conn"></span></header>

<section class="view on" id="v-race">
  <div id="racer"></div>
  <div id="clock">0:00.000</div>
  <div id="status" class="armed">Připraveno – čeká na průjezd</div>
  <div class="row">
    <button class="primary" onclick="post('/api/reset')">Nový závod</button>
    <button id="snd" onclick="sound=!sound;this.textContent=sound?'🔊':'🔇'">🔊</button>
  </div>
  <div class="row"><button id="nextb" onclick="post('/api/racers?next=1')"></button></div>
  <div class="chips" id="rchips"></div>
  <div class="chips" id="lapchips"></div>
  <div class="lbl">Počet kol (1 = start → cíl)</div>
  <table id="laps"></table>
</section>

<section class="view" id="v-res"><div class="cards">
  <div class="card"><h3>Výsledky</h3>
    <div class="seg" id="sortby"><button data-s="lap" class="sel">Nejlepší kolo</button><button data-s="run">Nejlepší jízda</button></div>
    <table class="lb" id="lb"></table>
    <div class="tip" id="lbempty">Zatím žádná jízda. Přidej závodníky, vyber, kdo jede, a jeď. Dokončená jízda se uloží sama.</div>
    <div class="row" style="margin-top:12px"><button onclick="post('/api/racers?undo=1').then(loadRacers)">Smazat poslední jízdu</button>
      <button class="danger" onclick="if(confirm('Opravdu vymazat všechny výsledky?'))post('/api/racers?clear=1').then(loadRacers)">Vymazat výsledky</button></div></div>
  <div class="card"><h3>Závodníci</h3>
    <div class="tip">Jezdí se postupně jedním autem. Před jízdou vyber na záložce Závod, kdo jede. Po dojetí tlačítko „Další“ předá auto dalšímu.</div>
    <form class="frm" onsubmit="event.preventDefault();addRacer(this)"><input name="n" placeholder="Jméno závodníka" maxlength="24" required autocomplete="off">
      <button class="primary">Přidat</button></form>
    <div class="rlist" id="rlist"></div></div>
</div></section>

<section class="view" id="v-cal"><div class="cal">
  <div class="pv">
    <div id="camwrap"><img id="cam" alt=""><canvas id="ov"></canvas></div>
    <div class="actrow"><b>Aktivita na čáře</b><span id="actv"></span></div>
    <div id="act"><div id="actbar"></div><div id="actth"></div></div>
    <div id="info"></div>
    <div id="lastev"></div>
  </div>
  <div>
    <p class="tip">Ťukni do náhledu, kam má vést čára. Při průjezdu auta musí aktivita přeskočit červenou značku, v klidu má být u nuly. U každého nastavení najdeš vysvětlení pod <b>?</b>.</p>
    <div class="tabs2" id="grp"></div>
    <div id="ctls"></div>
  </div>
</div></section>

<section class="view" id="v-set"><div class="cards">
  <div class="card"><h3>Stav</h3><div id="netst">…</div></div>
  <div class="card"><h3>Domácí Wi-Fi</h3>
    <div class="tip">Jen 2,4 GHz. Po uložení se kamera restartuje a připojí. Když se nepřipojí, naskočí zase Wi-Fi <b>RaceTrap</b>. Jde to i z Home Assistantu přes „Improv via BLE“.</div>
    <form class="frm" onsubmit="event.preventDefault();sendForm(this,'/api/wifi','Ukládám, kamera se restartuje…',$('wmsg'))">
      <input name="ssid" placeholder="Název sítě (SSID)" required autocomplete="off">
      <input name="pass" type="password" placeholder="Heslo">
      <button class="primary">Uložit a připojit</button><div class="msg" id="wmsg"></div></form></div>
  <div class="card"><h3>Home Assistant (MQTT)</h3>
    <div class="tip">Broker = IP Home Assistantu s doplňkem Mosquitto. Entity se v HA objeví samy.</div>
    <form class="frm" onsubmit="event.preventDefault();sendForm(this,'/api/mqtt','Uloženo, připojuji…',$('mmsg'))">
      <input name="host" id="mhost" placeholder="Broker, např. 192.168.1.10">
      <input name="port" id="mport" type="number" placeholder="Port (1883)">
      <input name="user" id="muser" placeholder="Uživatel" autocomplete="off">
      <input name="pass" type="password" placeholder="Heslo (prázdné = beze změny)">
      <button class="primary">Uložit</button><div class="msg" id="mmsg"></div></form></div>
  <div class="card"><h3>Aktualizace firmwaru</h3>
    <div class="tip">Soubor <code>firmware.bin</code> z <code>.pio/build/esp32s3cam/</code>. Trvá asi půl minuty, pak se kamera restartuje.</div>
    <form class="frm" onsubmit="event.preventDefault();upload(this)"><input type="file" name="fw" accept=".bin" required>
      <button class="primary">Nahrát</button><div class="msg" id="fwmsg"></div></form></div>
</div></section>

<div id="toast"></div>
<nav>
  <button class="sel" data-v="race"><b>⏱</b>Závod</button>
  <button data-v="res"><b>🏆</b>Výsledky</button>
  <button data-v="cal"><b>🎯</b>Kalibrace</button>
  <button data-v="set"><b>⚙</b>Nastavení</button>
</nav>
<script>
const $=id=>document.getElementById(id);
const fmt=ms=>{const m=Math.floor(ms/60000),s=Math.floor(ms/1000)%60,r=ms%1000;
  return m+':'+String(s).padStart(2,'0')+'.'+String(r).padStart(3,'0')};
let st=null,rxAt=0,lastCross=null,sound=true,cfgLoaded=false,editing=0,actx,view='race',grp=0;
// Every action goes through here: a failed request shows a toast instead of silently doing nothing.
function toast(t){const d=$('toast');d.textContent=t;d.style.display='block';clearTimeout(d.t);d.t=setTimeout(()=>d.style.display='none',4000)}
const post=(u,b)=>fetch(u,{method:'POST',body:b}).then(r=>{if(!r.ok)throw 0;return r})
  .catch(()=>{toast('Kamera neodpověděla, akce se neprovedla. Zkus to znovu.');return null});
const esc=t=>String(t).replace(/[&<>"]/g,c=>'&#'+c.charCodeAt(0)+';');

function beep(){if(!sound)return;actx=actx||new AudioContext();
  const o=actx.createOscillator(),g=actx.createGain();o.frequency.value=1200;
  g.gain.setValueAtTime(.3,actx.currentTime);g.gain.exponentialRampToValueAtTime(.001,actx.currentTime+.15);
  o.connect(g).connect(actx.destination);o.start();o.stop(actx.currentTime+.15)}

document.querySelector('nav').onclick=e=>{const b=e.target.closest('button');if(!b)return;view=b.dataset.v;
  document.querySelectorAll('nav button').forEach(x=>x.classList.toggle('sel',x==b));
  document.querySelectorAll('.view').forEach(x=>x.classList.toggle('on',x.id=='v-'+view));
  if(view=='set')netInfo();scrollTo(0,0)};

const LAPS=[1,3,5,10,0];
$('lapchips').innerHTML=LAPS.map(n=>'<button data-n="'+n+'">'+(n||'∞')+'</button>').join('');
$('lapchips').onclick=e=>{const b=e.target.closest('button');if(!b)return;post('/api/config?laps='+b.dataset.n);
  if(st)st.cfg.laps=+b.dataset.n;markLaps()};
function markLaps(){if(st)document.querySelectorAll('#lapchips button').forEach(b=>b.classList.toggle('sel',+b.dataset.n==st.cfg.laps))}

// ---- racers & results ----
let R={racers:[],runs:[],current:-1,next:-1},rev=-1,sortBy='lap';
async function addRacer(f){if(await post('/api/racers?add='+encodeURIComponent(f.n.value))){f.reset();loadRacers()}return false}
async function loadRacers(){try{R=await (await fetch('/api/racers')).json();renderRacers()}catch(e){}}
$('rchips').onclick=e=>{const b=e.target.closest('button');if(b)post('/api/racers?cur='+b.dataset.i)};
$('rlist').onclick=e=>{const b=e.target.closest('button');
  if(b&&confirm('Smazat závodníka '+R.racers[b.dataset.i]+' i s jeho jízdami?'))post('/api/racers?del='+b.dataset.i).then(loadRacers)};
$('sortby').onclick=e=>{const b=e.target.closest('button');if(!b)return;sortBy=b.dataset.s;
  document.querySelectorAll('#sortby button').forEach(x=>x.classList.toggle('sel',x==b));renderRacers()};
const f3=ms=>ms==null?'–':ms<60000?(ms/1000).toFixed(3).replace('.',','):fmt(ms);
function renderRacers(){
  $('rchips').innerHTML=R.racers.map((n,i)=>'<button data-i="'+i+'" class="'+(i==R.current?'sel':'')+'">'+esc(n)+'</button>').join('');
  $('rlist').innerHTML=R.racers.map((n,i)=>'<span>'+esc(n)+'<button data-i="'+i+'" title="Smazat">✕</button></span>').join('');
  const S=R.racers.map((n,i)=>({n,runs:0,laps:[],best:null,bestRun:null}));
  for(const [r,laps] of R.runs){const x=S[r];if(!x)continue;x.runs++;x.laps.push(...laps);
    const t=laps.reduce((a,b)=>a+b,0);if(x.bestRun==null||t<x.bestRun)x.bestRun=t;
    for(const l of laps)if(x.best==null||l<x.best)x.best=l}
  const key=sortBy=='lap'?'best':'bestRun';
  const rows=S.filter(x=>x.runs).sort((a,b)=>a[key]-b[key]);
  const top=rows.length?rows[0][key]:0;
  $('lbempty').style.display=rows.length?'none':'';
  $('lb').innerHTML=rows.length?'<tr><th>#</th><th>Jméno</th><th>Kolo s</th><th>Jízda s</th><th>Ø s</th><th>Jízd</th></tr>'+
    rows.map((x,i)=>'<tr><td>'+(i+1)+'</td><td>'+esc(x.n)+'</td><td>'+f3(x.best)+'</td><td>'+f3(x.bestRun)+'</td><td>'+
      f3(Math.round(x.laps.reduce((a,b)=>a+b,0)/x.laps.length))+'</td><td>'+x.runs+'</td></tr>').join(''):''}

// [id, api key, name, hint, min, max, step, unit, offValue, scale (api = shown * scale)]
const G=[['Čára',[
 ['lineX','lineX','Pozice čáry','Vodorovná poloha čáry. Nejrychleji ji nastavíš ťuknutím do náhledu.',0,159,1,' px'],
 ['stripW','stripW','Šířka čáry','Rychlé auto se mezi snímky posune o kus dál a úzkou čáru může „přeskočit“. Délka auta + šířka čáry musí být víc, než auto ujede za jeden snímek. Přesnost času to nezhorší.',1,64,1,' px'],
 ['ymin','ymin','Horní okraj','Odkud čára začíná (0 = úplně nahoře). Posuň dolů pod úroveň, kde chodí lidé.',0,99,1,' %'],
 ['ymax','ymax','Dolní okraj','Kde čára končí (100 = úplně dole).',1,100,1,' %']]],
 ['Citlivost',[
 ['pix','pix','Rozdíl jasu','Jak moc se musí pixel změnit, aby se počítal. Nižší = citlivější, ale víc falešných průjezdů (stíny, šum). Obvykle 20–40.',5,120,1,''],
 ['area','area','Zakrytí čáry','Kolik procent čáry musí auto zakrýt (červená značka u Aktivity). Malé nebo vzdálené auto = nižší hodnota.',1,80,1,' %'],
 ['cool','cool','Pauza po průjezdu','Jak dlouho po průjezdu se čára nehlídá, aby se jedno auto nezapočítalo dvakrát. Nastav kratší než nejrychlejší kolo.',0.5,30,0.5,' s',undefined,1000]]],
 ['Filtr na lidi',[
 ['maxp','maxp','Max. velikost','Co zakryje víc čáry než tolik, je moc velké na auto (noha, člověk) a ignoruje se. 100 = vypnuto. Zkus 50–60 %.',5,100,1,' %',100],
 ['maxms','maxms','Max. doba na čáře','Auto projede rychle, člověk pomalu. Co je na čáře déle, se ignoruje. 0 = vypnuto. Zkus 300–500 ms.',0,2000,50,' ms',0]]]];
const C=G.flatMap(g=>g[1]);
const fmtV=(c,v)=>(c[8]!==undefined&&+v===c[8])?'vyp.':String(v).replace('.',',')+c[7];
$('grp').innerHTML=G.map((g,i)=>'<button data-g="'+i+'">'+g[0]+'</button>').join('')+'<button data-g="9">Log</button>';
$('ctls').innerHTML=G.map((g,i)=>'<div data-gi="'+i+'">'+g[1].map(c=>
  '<div class="ctl"><div class="hd"><span>'+c[2]+'</span><button class="q" data-q="1">?</button><span class="val" id="v_'+c[0]+'"></span></div>'+
  '<div class="hint">'+c[3]+'</div><div class="in"><button data-d="-1" data-id="'+c[0]+'">−</button>'+
  '<input type="range" id="'+c[0]+'" min="'+c[4]+'" max="'+c[5]+'" step="'+c[6]+'"><button data-d="1" data-id="'+c[0]+'">+</button></div></div>').join('')+'</div>').join('');
function showGrp(i){grp=i;document.querySelectorAll('#grp button').forEach(b=>b.classList.toggle('sel',+b.dataset.g==i));
  document.querySelectorAll('[data-gi]').forEach(d=>d.style.display=+d.dataset.gi==i?'':'none')}
$('ctls').insertAdjacentHTML('beforeend','<div data-gi="9"><div class="tip">Každý průjezd přes čáru s verdiktem a snímkem z okamžiku, kdy byl objekt na čáře nejvíc (červeně, co se na čáře změnilo). Ťukni na snímek pro zvětšení. U zamítnutých je návod, co upravit, pokud to bylo auto.</div>'+
  '<div id="log"></div><div class="row"><button onclick="post(\'/api/log\',\'clear=1\')">Vymazat log</button></div></div>');
$('grp').onclick=e=>{const b=e.target.closest('button');if(b)showGrp(+b.dataset.g)};showGrp(0);
$('log').onclick=e=>{const t=e.target.closest('.th');if(t)t.parentNode.classList.toggle('big')};

// ---- pass log ----
let lseq=-1,LOG=[];
const sec=ms=>String(Math.round(ms/100)/10).replace('.',',')+' s';
function verdict(e){const p=e.peak+' %',d=e.dur+' ms';
  switch(e.res){
  case 0:return['ok','✅ Započítáno','Kdyby to nebylo auto: Max. velikost pod '+p+(e.dur>50?' nebo Max. doba pod '+d:'')+'.'];
  case 1:return['no','❌ Moc velké: '+p+' > max '+e.maxp+' %','Bylo to auto? Zvyš Max. velikost na '+p+' nebo víc.'];
  case 2:return['no','❌ Moc dlouho: '+d+' > max '+e.maxms+' ms','Bylo to auto? Zvyš Max. dobu nad '+d+'.'];
  case 3:return['wk','⚠ Slabé: '+p+' < práh '+e.area+' %','Bylo to auto? Sniž Zakrytí čáry na '+p+' nebo níž, případně Rozdíl jasu, nebo rozšiř čáru.'];
  case 4:return['wk','⏸ Během pauzy po průjezdu ('+sec(e.cool)+')','Bylo to další kolo? Zkrať Pauzu po průjezdu.'];
  default:return['no','🔒 Zůstalo stát na čáře přes 5 s','Pozadí se přeučilo. Něco tam leží nebo stojí.'];}}
async function loadLog(){try{const r=await (await fetch('/api/log')).json(),t=Date.now();
  LOG=r.ev.map(e=>Object.assign(e,{at:new Date(t-e.ago)}));renderLog(r.img)}catch(e){}}
function renderLog(img){const w=st.cfg.w,x=st.cfg.lineX-Math.floor(st.cfg.stripW/2);
  const e0=LOG[0];if(e0){const v=verdict(e0);$('lastev').innerHTML='Poslední: '+v[1]}else $('lastev').textContent='';
  $('log').innerHTML=LOG.length?LOG.map(e=>{const v=verdict(e);
    return '<div class="ev '+v[0]+'">'+(img?'<div class="th"><img loading="lazy" src="/api/log.jpg?id='+e.id+'" alt="">'+
      '<i style="left:'+(x/w*100)+'%;width:'+(Math.max(st.cfg.stripW,2)/w*100)+'%;top:'+e.top+'%;height:'+Math.max(e.bot-e.top,2)+'%"></i></div>':'')+
      '<div><b>'+v[1]+'</b><small>'+e.at.toLocaleTimeString('cs')+' · zakrytí '+e.peak+' % · na čáře '+e.dur+' ms · výška '+e.top+'–'+e.bot+' % snímku</small>'+
      '<small class="fix">'+v[2]+'</small></div></div>'}).join(''):'<div class="tip">Zatím nic. Projeď autem přes čáru.</div>'}
const send=c=>post('/api/config?'+c[1]+'='+Math.round($(c[0]).value*(c[9]||1)));
const show=c=>{$('v_'+c[0]).textContent=fmtV(c,$(c[0]).value)};
for(const c of C){const el=$(c[0]);el.oninput=()=>{show(c);editing=Date.now();draw()};el.onchange=()=>send(c)}
$('ctls').onclick=e=>{const b=e.target.closest('button');if(!b)return;
  if(b.dataset.q){b.closest('.ctl').classList.toggle('open');return}
  const c=C.find(c=>c[0]==b.dataset.id),el=$(c[0]);
  el.value=Math.round((+el.value+b.dataset.d*c[6])*100)/100;show(c);editing=Date.now();draw();send(c)};

function draw(){const c=$('ov');if(!st||view!='cal')return;
  c.width=st.cfg.w;c.height=st.cfg.h;const x=+$('lineX').value,w=+$('stripW').value;
  const g=c.getContext('2d');g.clearRect(0,0,c.width,c.height);
  const y0=Math.floor(c.height*$('ymin').value/100),y1=Math.floor(c.height*$('ymax').value/100);
  g.fillStyle='rgba(0,0,0,.5)';g.fillRect(0,0,c.width,y0);g.fillRect(0,y1,c.width,c.height-y1);
  g.fillStyle=st.activity>=st.cfg.area?'rgba(255,50,50,.65)':'rgba(50,220,120,.55)';
  g.fillRect(x-Math.floor(w/2),y0,Math.max(w,1),Math.max(y1-y0,1))}
$('ov').onclick=e=>{if(!st)return;const r=e.target.getBoundingClientRect();
  $('lineX').value=Math.round((e.clientX-r.left)/r.width*st.cfg.w);$('lineX').oninput();send(C[0])};

async function poll(){
  try{const s=await (await fetch('/api/state')).json();st=s;rxAt=performance.now();$('conn').textContent=s.fps+' fps';
    if(lastCross!==null&&s.crossings>lastCross)beep();lastCross=s.crossings;
    if(!cfgLoaded||Date.now()-editing>2000){for(const c of C){$(c[0]).value=s.cfg[c[1]]/(c[9]||1);show(c)}cfgLoaded=true}
    markLaps();
    if(s.rev!==rev){rev=s.rev;loadRacers()}
    $('racer').innerHTML=s.racer?esc(s.racer)+'<small>právě jede</small>':(R.racers.length?'<small>Vyber, kdo jede</small>':'');
    const nx=R.racers[R.next];
    $('nextb').style.display=(s.state=='finished'||(s.cfg.laps==0&&s.laps.length))&&R.racers.length>1&&nx!==undefined?'inline-block':'none';
    if(nx!==undefined)$('nextb').textContent='Další: '+nx+' ▶';
    const lbl={armed:'Připraveno – čeká na průjezd',running:'Jede!',finished:'Cíl'};
    $('status').textContent=lbl[s.state]+(s.cfg.laps!=1?' · kolo '+(s.laps.length+(s.state=='running'?1:0))+(s.cfg.laps?'/'+s.cfg.laps:''):'');
    $('status').className=s.state;
    if(view=='race')renderLaps(s);
    if(view=='cal'){$('actv').textContent=s.activity+' % (práh '+s.cfg.area+' %)';
      $('actbar').style.width=s.activity+'%';$('actth').style.left=s.cfg.area+'%';
      $('actbar').style.background=s.activity>=s.cfg.area?'var(--bad)':'var(--ok)';
      $('info').textContent=s.fps+' fps → přesnost ±'+Math.round(1000/Math.max(s.fps,1))+' ms · odfiltrováno: '+s.rejected;draw();
      if(s.lseq!==lseq){lseq=s.lseq;loadLog()}}
  }catch(e){$('status').textContent='Spojení ztraceno…';$('status').className='armed';$('conn').textContent='offline'}
  setTimeout(poll,100)}

function renderLaps(s){const best=s.laps.length?Math.min(...s.laps):null;
  $('laps').innerHTML=s.laps.length?'<tr><th>Kolo</th><th>Čas</th><th>Rozdíl</th></tr>'+
  s.laps.map((t,i)=>'<tr class="'+(t===best&&s.laps.length>1?'best':'')+'"><td>'+(i+1)+'</td><td>'+fmt(t)+
  '</td><td>'+(s.laps.length>1?(t===best?'nejlepší':'+'+((t-best)/1000).toFixed(3)):'')+'</td></tr>').reverse().join(''):''}

function tick(){if(st){const live=st.state=='running'?st.elapsed+(performance.now()-rxAt):st.elapsed;
  $('clock').textContent=fmt(Math.floor(live))}requestAnimationFrame(tick)}

const camImg=$('cam');camImg.onload=()=>setTimeout(cam,250);camImg.onerror=()=>setTimeout(cam,1000);
function cam(){if(view=='cal')camImg.src='/snapshot.jpg?'+Date.now();else setTimeout(cam,400)}

async function sendForm(f,url,msg,out){const b=new URLSearchParams(new FormData(f));
  if(!b.get('pass'))b.delete('pass');
  try{const r=await fetch(url,{method:'POST',body:b});out.textContent=r.ok?msg:'Chyba: '+await r.text()}catch(e){out.textContent=msg}
  setTimeout(netInfo,1500);return false}
async function upload(f){const m=$('fwmsg');m.textContent='Nahrávám…';
  try{const r=await fetch('/update',{method:'POST',body:new FormData(f)});m.textContent=await r.text()}catch(e){m.textContent='Spojení přerušeno (kamera se asi restartuje)'}
  return false}
const MQ={'-4':'broker neodpovídá (timeout)','-3':'spojení spadlo','-2':'broker nedostupný (IP, port, firewall, běží Mosquitto?)','-1':'odpojeno',
 1:'nepodporovaná verze MQTT',2:'odmítnuté ID klienta',3:'broker nedostupný',4:'špatné jméno nebo heslo',5:'nepovolený přístup (jméno/heslo)'};
async function netInfo(){try{const n=await (await fetch('/api/net')).json(),q=n.mqtt;
  $('netst').innerHTML='Firmware <b>'+n.fw+'</b><br>Wi-Fi: '+(n.sta?'<b>'+esc(n.ssid)+'</b> · '+n.ip+' · signál '+n.rssi+' dBm':'nepřipojeno')+
   (n.ap?'<br>Běží záložní Wi-Fi RaceTrap':'')+'<br>MQTT: '+(!q.host?'nenastaveno':q.connected?'<span style="color:var(--ok)">připojeno</span>':
   '<span style="color:var(--bad)">nepřipojeno'+(MQ[q.rc]?' – '+MQ[q.rc]:'')+(q.rc?' (kód '+q.rc+')':'')+'</span>');
  if(!$('mhost').value){$('mhost').value=q.host;$('mport').value=q.port;$('muser').value=q.user}}catch(e){}}
setInterval(()=>{if(view=='set')netInfo()},3000);

poll();tick();cam();
</script></body></html>)HTML";
