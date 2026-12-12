#pragma once
#include <pgmspace.h>

// Single-page UI. Polls /api/state at 10 Hz, interpolates the clock locally.
static const char INDEX_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang="cs"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>RaceTrap</title>
<style>
:root{color-scheme:dark;font-family:system-ui,sans-serif}
body{margin:0;background:#111;color:#eee}
main{max-width:720px;margin:auto;padding:16px}
h1{margin:0 0 8px;font-size:20px}
#clock{font:700 clamp(48px,16vw,120px)/1 ui-monospace,monospace;text-align:center;margin:16px 0}
#status{text-align:center;color:#aaa;margin-bottom:12px}
.armed{color:#fc3}.running{color:#3d7}.finished{color:#6af}
button{font-size:18px;padding:12px 20px;border:0;border-radius:8px;background:#333;color:#eee}
button.primary{background:#e33;color:#fff}
.row{display:flex;gap:8px;flex-wrap:wrap;align-items:center;justify-content:center}
table{width:100%;border-collapse:collapse;margin-top:12px;font-family:ui-monospace,monospace}
td,th{padding:6px;border-bottom:1px solid #333;text-align:right}
tr.best td{color:#3d7;font-weight:700}
details{margin-top:20px;background:#1b1b1b;border-radius:8px;padding:12px}
summary{cursor:pointer;font-weight:600}
#camwrap{position:relative;margin:12px 0}
#cam,#ov{width:100%;image-rendering:pixelated;display:block}
#ov{position:absolute;inset:0;cursor:crosshair}
label{display:grid;grid-template-columns:150px 1fr 56px;gap:8px;align-items:center;margin:6px 0}
#act{height:14px;background:#333;border-radius:7px;position:relative;overflow:hidden}
#actbar{height:100%;background:#3d7;width:0}
#actth{position:absolute;top:0;bottom:0;width:2px;background:#e33}
small{color:#888}
</style></head><body><main>
<h1>🏁 RaceTrap</h1>
<div id="clock">0:00.000</div>
<div id="status" class="armed">Připraveno – čeká na průjezd</div>
<div class="row">
  <button class="primary" onclick="post('/api/reset')">Nový závod</button>
  <button onclick="sound=!sound;this.textContent=sound?'🔊 Zvuk':'🔇 Zvuk'">🔊 Zvuk</button>
</div>
<table id="laps"></table>

<details id="cal"><summary>Kalibrace</summary>
<p><small>Klikni do obrázku, kam má vést čára. Při průjezdu musí aktivita přeskočit červený práh, v klidu má být u nuly.</small></p>
<div id="camwrap"><img id="cam" alt="náhled"><canvas id="ov"></canvas></div>
<div id="act"><div id="actbar"></div><div id="actth"></div></div>
<p><small id="info"></small></p>
<label>Pozice čáry (px)<input type="range" id="lineX" min="0" max="159"><span></span></label>
<label>Šířka pruhu (px)<input type="range" id="stripW" min="1" max="32"><span></span></label>
<label>Citlivost pixelu<input type="range" id="pix" min="5" max="120"><span></span></label>
<label>Práh plochy (%)<input type="range" id="area" min="1" max="80"><span></span></label>
<label>Cooldown (ms)<input type="range" id="cool" min="100" max="5000" step="100"><span></span></label>
<label>Počet kol (0 = ∞)<input type="range" id="laps_t" min="0" max="20"><span></span></label>
</details>
</main>
<script>
const $=id=>document.getElementById(id);
const fmt=ms=>{const m=Math.floor(ms/60000),s=Math.floor(ms/1000)%60,r=ms%1000;
  return m+':'+String(s).padStart(2,'0')+'.'+String(r).padStart(3,'0')};
let st=null,rxAt=0,lastCross=null,sound=true,cfgLoaded=false,editing=0,actx;
const post=(u,b)=>fetch(u,{method:'POST',body:b});

function beep(){if(!sound)return;actx=actx||new AudioContext();
  const o=actx.createOscillator(),g=actx.createGain();o.frequency.value=1200;
  g.gain.setValueAtTime(.3,actx.currentTime);g.gain.exponentialRampToValueAtTime(.001,actx.currentTime+.15);
  o.connect(g).connect(actx.destination);o.start();o.stop(actx.currentTime+.15)}

const F={lineX:'lineX',stripW:'stripW',pix:'pix',area:'area',cool:'cool',laps_t:'laps'};
for(const id in F){const el=$(id);
  el.oninput=()=>{el.nextElementSibling.textContent=el.value;editing=Date.now();draw()};
  el.onchange=()=>post('/api/config?'+F[id]+'='+el.value)}

function draw(){const c=$('ov'),img=$('cam');if(!st)return;
  c.width=st.cfg.w;c.height=st.cfg.h;const x=+$('lineX').value,w=+$('stripW').value;
  const g=c.getContext('2d');g.clearRect(0,0,c.width,c.height);
  g.fillStyle=st.activity>=st.cfg.area?'rgba(255,50,50,.6)':'rgba(50,220,120,.5)';
  g.fillRect(x-Math.floor(w/2),0,Math.max(w,1),c.height)}

$('ov').onclick=e=>{if(!st)return;const r=e.target.getBoundingClientRect();
  const x=Math.round((e.clientX-r.left)/r.width*st.cfg.w);
  $('lineX').value=x;$('lineX').oninput();post('/api/config?lineX='+x)};

async function poll(){
  try{const s=await (await fetch('/api/state')).json();st=s;rxAt=performance.now();
    if(lastCross!==null&&s.crossings>lastCross)beep();lastCross=s.crossings;
    if(!cfgLoaded||Date.now()-editing>2000){for(const id in F){$(id).value=s.cfg[F[id]];$(id).nextElementSibling.textContent=s.cfg[F[id]]}cfgLoaded=true}
    $('actbar').style.width=s.activity+'%';$('actth').style.left=s.cfg.area+'%';
    $('actbar').style.background=s.activity>=s.cfg.area?'#e33':'#3d7';
    $('info').textContent=s.fps+' fps → přesnost cca ±'+Math.round(1000/Math.max(s.fps,1))+' ms';
    const lbl={armed:'Připraveno – čeká na průjezd',running:'Jede!',finished:'Cíl'};
    $('status').textContent=lbl[s.state]+(s.cfg.laps!=1?' · kolo '+(s.laps.length+(s.state=='running'?1:0))+(s.cfg.laps?'/'+s.cfg.laps:''):'');
    $('status').className=s.state;
    renderLaps(s);draw();
  }catch(e){$('status').textContent='Spojení ztraceno…';$('status').className='armed'}
  setTimeout(poll,100)}

function renderLaps(s){const best=s.laps.length?Math.min(...s.laps):null;
  $('laps').innerHTML=s.laps.length?'<tr><th>Kolo</th><th>Čas</th><th>Rozdíl</th></tr>'+
  s.laps.map((t,i)=>'<tr class="'+(t===best&&s.laps.length>1?'best':'')+'"><td>'+(i+1)+'</td><td>'+fmt(t)+
  '</td><td>'+(s.laps.length>1?(t===best?'nejlepší':'+'+((t-best)/1000).toFixed(3)):'')+'</td></tr>').reverse().join(''):''}

function tick(){if(st){const live=st.state=='running'?st.elapsed+(performance.now()-rxAt):st.elapsed;
  $('clock').textContent=fmt(Math.floor(live))}requestAnimationFrame(tick)}

const camImg=$('cam');camImg.onload=()=>setTimeout(cam,300);camImg.onerror=()=>setTimeout(cam,1000);
function cam(){if($('cal').open)camImg.src='/snapshot.jpg?'+Date.now();else setTimeout(cam,500)}

poll();tick();cam();
</script></body></html>)HTML";
