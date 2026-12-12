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
summary{cursor:pointer;font-weight:600;font-size:18px;padding:8px 0}
#camwrap{position:relative;margin:12px 0;aspect-ratio:4/3;background:#000;border-radius:8px;overflow:hidden}
#cam,#ov{position:absolute;inset:0;width:100%;height:100%;image-rendering:pixelated;display:block}
#ov{cursor:crosshair}
#act{height:24px;background:#333;border-radius:12px;position:relative;overflow:hidden;margin-top:8px}
#actbar{height:100%;background:#3d7;width:0;transition:width .1s}
#actth{position:absolute;top:0;bottom:0;width:3px;background:#e33}
h3{margin:22px 0 4px;font-size:17px}
.ctl{background:#232323;border-radius:10px;padding:12px;margin:10px 0}
.ctl .hd{display:flex;justify-content:space-between;align-items:baseline;gap:8px;font-weight:600}
.ctl .val{font:700 20px ui-monospace,monospace;color:#6af;white-space:nowrap}
.ctl .hint{color:#999;font-size:14px;margin:4px 0 8px;line-height:1.35}
.ctl .in{display:flex;align-items:center;gap:10px}
.ctl button{width:48px;height:48px;padding:0;font-size:26px;flex:none}
input[type=range]{flex:1;height:48px;margin:0;accent-color:#6af}
input[type=range]::-webkit-slider-thumb{width:32px;height:32px}
input[type=range]::-moz-range-thumb{width:32px;height:32px}
.frm{display:flex;flex-direction:column;gap:10px}
.frm input{font-size:18px;padding:12px;border-radius:8px;border:1px solid #444;background:#1b1b1b;color:#eee;min-height:24px}
code{background:#333;padding:1px 4px;border-radius:4px}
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
<p class="hint" style="color:#aaa;line-height:1.4">Postup: 1) ťukni do náhledu, kam má vést čára, 2) nech projet auto a sleduj pruh <b>Aktivita</b>: při průjezdu musí přeskočit červenou značku, v klidu má být u nuly, 3) když chytá i tebe, ořízni pruh na trať a zapni filtry.</p>
<div id="camwrap"><img id="cam" alt="náhled kamery"><canvas id="ov"></canvas></div>
<div class="hd" style="display:flex;justify-content:space-between"><b>Aktivita na čáře</b><span id="actv"></span></div>
<div id="act"><div id="actbar"></div><div id="actth"></div></div>
<p><small id="info"></small></p>
<div id="ctls"></div>
</details>
<details id="net"><summary>Wi-Fi, Home Assistant a aktualizace</summary>
<p class="hint" id="netst" style="color:#aaa"></p>
<h3>Domácí Wi-Fi</h3>
<p class="hint" style="color:#999">Jen 2,4 GHz. Po uložení se kamera restartuje a připojí. Když se nepřipojí, zase naskočí Wi-Fi <b>RaceTrap</b>. Jde to i z Home Assistantu: kamera bez sítě se v HA ukáže jako nové zařízení „Improv via BLE“.</p>
<form class="frm" onsubmit="return sendForm(this,'/api/wifi','Ukládám, kamera se restartuje…')">
<input name="ssid" placeholder="Název sítě (SSID)" required autocomplete="off">
<input name="pass" type="password" placeholder="Heslo">
<button class="primary">Uložit a připojit</button></form>
<h3>Home Assistant (MQTT)</h3>
<p class="hint" style="color:#999">Adresa MQTT brokeru (třeba IP Home Assistantu s doplňkem Mosquitto). Entity se v HA objeví samy: stav, poslední a nejlepší kolo, celkový čas, počet kol a tlačítko Nový závod.</p>
<form class="frm" onsubmit="return sendForm(this,'/api/mqtt','Uloženo')">
<input name="host" id="mhost" placeholder="Broker, např. 192.168.1.10">
<input name="port" id="mport" type="number" placeholder="Port (1883)">
<input name="user" id="muser" placeholder="Uživatel" autocomplete="off">
<input name="pass" type="password" placeholder="Heslo (prázdné = beze změny)">
<button class="primary">Uložit</button></form>
<h3>Aktualizace firmwaru</h3>
<p class="hint" style="color:#999">Vyber soubor <code>firmware.bin</code> (z <code>.pio/build/esp32s3cam/</code>). Nahrání trvá asi půl minuty, pak se kamera restartuje.</p>
<form class="frm" onsubmit="return upload(this)"><input type="file" name="fw" accept=".bin" required>
<button class="primary">Nahrát</button></form>
<p class="hint" id="fwmsg"></p>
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

// [id, api key, group, name, hint, min, max, step, unit, offValue, scale (api = shown * scale)]
const C=[
 ['lineX','lineX','1. Kde je čára','Pozice čáry','Vodorovná poloha čáry v obraze. Nejrychleji ji nastavíš ťuknutím do náhledu.',0,159,1,' px'],
 ['stripW','stripW','','Šířka čáry','Jak široký pruh se hlídá. Rychlé auto se mezi dvěma snímky posune o kus dál, a když je pruh moc úzký, může ho „přeskočit“. Pruh + délka auta musí být víc, než auto ujede za jeden snímek (viz FPS dole). Přesnost času to nezhorší.',1,64,1,' px'],
 ['ymin','ymin','','Horní okraj čáry','Odkud čára začíná (0 = úplně nahoře). Posuň dolů pod úroveň, kde chodí lidé, ať hlídáš jen trať.',0,99,1,' %'],
 ['ymax','ymax','','Dolní okraj čáry','Kde čára končí (100 = úplně dole).',1,100,1,' %'],
 ['pix','pix','2. Citlivost','Rozdíl jasu','Jak moc se musí pixel změnit, aby se počítal. Nižší = citlivější, ale víc falešných průjezdů (stíny, šum). Obvykle 20–40.',5,120,1,''],
 ['area','area','','Kolik čáry musí auto zakrýt','Kolik procent čáry se musí změnit, aby to byl průjezd (červená značka u Aktivity). Malé auto daleko = nižší hodnota.',1,80,1,' %'],
 ['maxp','maxp','3. Filtr proti člověku','Max. velikost objektu','Co zakryje víc čáry než tolik, je moc velké na auto (noha, člověk) a ignoruje se. 100 = vypnuto.',5,100,1,' %',100],
 ['maxms','maxms','','Max. doba na čáře','Auto čárou projede rychle, člověk pomalu. Co je na čáře déle, se ignoruje. 0 = vypnuto. Zkus 300–500 ms.',0,2000,50,' ms',0],
 ['cool','cool','4. Závod','Pauza po průjezdu','Jak dlouho po průjezdu se čára nehlídá, aby jedno auto nezapočítalo dvakrát. Nastav o kus kratší, než je nejrychlejší kolo (např. 2 s).',0.5,30,0.5,' s',undefined,1000],
 ['laps_t','laps','','Počet kol','Po kolika kolech se čas zastaví. 1 = start a cíl, 0 = neomezeně.',0,20,1,'',0],
];
const fmtV=(c,v)=>(c[9]!==undefined&&+v===c[9])?(c[0]=='laps_t'?'∞':'vyp.'):v+c[8];
{let h='';for(const c of C){if(c[2])h+='<h3>'+c[2]+'</h3>';
  h+='<div class="ctl"><div class="hd"><span>'+c[3]+'</span><span class="val" id="v_'+c[0]+'"></span></div>'+
  '<div class="hint">'+c[4]+'</div><div class="in"><button data-d="-1" data-id="'+c[0]+'">−</button>'+
  '<input type="range" id="'+c[0]+'" min="'+c[5]+'" max="'+c[6]+'" step="'+c[7]+'"><button data-d="1" data-id="'+c[0]+'">+</button></div></div>'}
 $('ctls').innerHTML=h}
const send=c=>post('/api/config?'+c[1]+'='+Math.round($(c[0]).value*(c[10]||1)));
const show=c=>{$('v_'+c[0]).textContent=fmtV(c,$(c[0]).value)};
for(const c of C){const el=$(c[0]);
  el.oninput=()=>{show(c);editing=Date.now();draw()};
  el.onchange=()=>send(c)}
$('ctls').onclick=e=>{const b=e.target.closest('button');if(!b)return;const c=C.find(c=>c[0]==b.dataset.id),el=$(c[0]);
  el.value=Math.round((+el.value+b.dataset.d*c[7])*100)/100;show(c);editing=Date.now();draw();send(c)};

function draw(){const c=$('ov'),img=$('cam');if(!st)return;
  c.width=st.cfg.w;c.height=st.cfg.h;const x=+$('lineX').value,w=+$('stripW').value;
  const g=c.getContext('2d');g.clearRect(0,0,c.width,c.height);
  g.fillStyle=st.activity>=st.cfg.area?'rgba(255,50,50,.6)':'rgba(50,220,120,.5)';
  const y0=Math.floor(c.height*$('ymin').value/100),y1=Math.floor(c.height*$('ymax').value/100);
  g.fillRect(x-Math.floor(w/2),y0,Math.max(w,1),Math.max(y1-y0,1));
  g.fillStyle='rgba(0,0,0,.45)';g.fillRect(0,0,c.width,y0);g.fillRect(0,y1,c.width,c.height-y1)}

$('ov').onclick=e=>{if(!st)return;const r=e.target.getBoundingClientRect();
  const x=Math.round((e.clientX-r.left)/r.width*st.cfg.w);
  $('lineX').value=x;$('lineX').oninput();send(C[0])};

async function poll(){
  try{const s=await (await fetch('/api/state')).json();st=s;rxAt=performance.now();
    if(lastCross!==null&&s.crossings>lastCross)beep();lastCross=s.crossings;
    if(!cfgLoaded||Date.now()-editing>2000){for(const c of C){$(c[0]).value=s.cfg[c[1]]/(c[10]||1);show(c)}cfgLoaded=true}
    $('actv').textContent=s.activity+' % / práh '+s.cfg.area+' %';
    $('actbar').style.width=s.activity+'%';$('actth').style.left=s.cfg.area+'%';
    $('actbar').style.background=s.activity>=s.cfg.area?'#e33':'#3d7';
    $('info').textContent=s.fps+' fps → přesnost cca ±'+Math.round(1000/Math.max(s.fps,1))+' ms · odfiltrováno: '+s.rejected;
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

async function sendForm(f,url,msg){const b=new URLSearchParams(new FormData(f));
  if(!b.get('pass'))b.delete('pass');
  const r=await fetch(url,{method:'POST',body:b});$('netst').textContent=r.ok?msg:'Chyba: '+await r.text();netInfo();return false}
async function upload(f){const m=$('fwmsg');m.textContent='Nahrávám…';
  try{const r=await fetch('/update',{method:'POST',body:new FormData(f)});m.textContent=await r.text()}catch(e){m.textContent='Spojení přerušeno (kamera se asi restartuje)'}
  return false}
const MQ={'-4':'broker neodpovídá (timeout)','-3':'spojení spadlo','-2':'broker nedostupný (IP/port/firewall, běží Mosquitto?)','-1':'odpojeno',
 1:'nepodporovaná verze MQTT',2:'odmítnuté ID klienta',3:'broker nedostupný',4:'špatné jméno nebo heslo',5:'nepovolený přístup (jméno/heslo)'};
async function netInfo(){try{const n=await (await fetch('/api/net')).json();
  $('netst').textContent='Firmware '+n.fw+' · '+(n.sta?'Wi-Fi „'+n.ssid+'“ ('+n.ip+', signál '+n.rssi+' dBm)':'domácí Wi-Fi nepřipojená')+
   (n.ap?' · běží záložní Wi-Fi RaceTrap':'')+' · MQTT: '+(n.mqtt.host?(n.mqtt.connected?'připojeno':'nepřipojeno'+(MQ[n.mqtt.rc]?' – '+MQ[n.mqtt.rc]:'')+(n.mqtt.rc?' (kód '+n.mqtt.rc+')':'')):'nenastaveno');
  if(!$('mhost').value){$('mhost').value=n.mqtt.host;$('mport').value=n.mqtt.port;$('muser').value=n.mqtt.user}}catch(e){}}
$('net').ontoggle=()=>{if($('net').open)netInfo()};setInterval(()=>{if($('net').open)netInfo()},3000);

poll();tick();cam();
</script></body></html>)HTML";
