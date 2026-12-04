#pragma once
#include <Arduino.h>

// Pages are embedded in the firmware and must be fully self-contained: in
// setup mode the browser has no internet access.

const char STYLE_CSS[] PROGMEM = R"rawliteral(:root{--bg:#f4f1ec;--card:#fff;--ink:#2a2622;--dim:#7a7168;--line:#e2dcd3;--accent:#b4571e;--ok:#3c7a44;--warn:#b07a12;--bad:#a8332b;--s1:#2a78d6;--s2:#eb6834;--s3:#1baf7a;--s4:#7d5bd0;--s5:#9a6b00;--s6:#c0367a}
/* Dark follows the system unless the theme button picks light or dark (data-theme on <html>). */
@media(prefers-color-scheme:dark){:root:not([data-theme=light]){--bg:#1b1917;--card:#262320;--ink:#ece7e0;--dim:#9c9389;--line:#3a3531;--accent:#e08a4f;--ok:#7fc088;--warn:#e0b050;--bad:#e5766d;--s1:#3987e5;--s2:#d95926;--s3:#199e70;--s4:#9a7ee8;--s5:#d6a63a;--s6:#e06aa5}}
:root[data-theme=dark]{--bg:#1b1917;--card:#262320;--ink:#ece7e0;--dim:#9c9389;--line:#3a3531;--accent:#e08a4f;--ok:#7fc088;--warn:#e0b050;--bad:#e5766d;--s1:#3987e5;--s2:#d95926;--s3:#199e70;--s4:#9a7ee8;--s5:#d6a63a;--s6:#e06aa5}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.45 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
header{display:flex;flex-wrap:wrap;align-items:center;justify-content:space-between;gap:8px 12px;padding:14px 16px;border-bottom:1px solid var(--line)}
h1{font-size:18px;margin:0}
nav a{color:var(--dim);text-decoration:none;margin-left:14px;padding:4px 0}
nav a.on{color:var(--accent);border-bottom:2px solid var(--accent)}
#theme{margin-left:14px;padding:3px 10px;font-size:13px;color:var(--dim)}
main{max-width:720px;margin:0 auto;padding:16px;display:grid;gap:14px}
section{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:14px 16px}
h2{font-size:13px;letter-spacing:.06em;text-transform:uppercase;color:var(--dim);margin:0 0 10px}
dl{display:grid;grid-template-columns:auto 1fr;gap:6px 16px;margin:0}
dt{color:var(--dim)}dd{margin:0;text-align:right;word-break:break-word}
.tiles{display:grid;grid-template-columns:repeat(auto-fit,minmax(130px,1fr));gap:10px}
.tile{border:1px solid var(--line);border-radius:8px;padding:10px 12px}
.tile b{display:block;font-size:22px;font-weight:600}
.tile span{color:var(--dim);font-size:13px;white-space:pre-line}
.ok{color:var(--ok)}.warn{color:var(--warn)}.bad{color:var(--bad)}.dim{color:var(--dim)}
label{display:block;color:var(--dim);font-size:14px;margin:12px 0 4px}
input[type=text],input[type=password]{width:100%;padding:10px;border:1px solid var(--line);border-radius:8px;background:var(--bg);color:var(--ink);font:inherit}
button{font:inherit;padding:10px 16px;border-radius:8px;border:1px solid var(--line);background:var(--card);color:var(--ink);cursor:pointer}
button.primary{background:var(--accent);border-color:var(--accent);color:#fff}
button:disabled{opacity:.5;cursor:default}
.row{display:flex;gap:10px;flex-wrap:wrap;align-items:center;margin-top:14px}
ul.nets{list-style:none;margin:0;padding:0;max-height:260px;overflow:auto}
ul.nets li{display:flex;justify-content:space-between;gap:10px;padding:9px 4px;border-bottom:1px solid var(--line);cursor:pointer}
ul.nets li:last-child{border-bottom:0}
ul.nets small{color:var(--dim);white-space:nowrap}
p{margin:8px 0 0}
.seg{display:flex;flex-wrap:wrap;gap:6px}
.seg button{padding:5px 11px;font-size:14px}
.seg button.on{background:var(--accent);border-color:var(--accent);color:#fff}
.fanrow{display:flex;align-items:center;gap:12px;padding:8px 0;border-bottom:1px solid var(--line)}
.fanrow span{flex:1}.fanrow b{font-weight:600;min-width:2.2em}
.fanrow .seg{flex-wrap:nowrap;gap:4px}
.fanrow input.spd{width:4.2em;padding:4px 6px;margin:0}
.legend{display:flex;flex-wrap:wrap;gap:4px 14px;font-size:14px;margin:10px 0 2px}
.legend i,.tip i{display:inline-block;width:10px;height:10px;border-radius:50%;margin-right:6px}
.chart{position:relative;margin-top:6px;touch-action:pan-y}
.chart svg{display:block}
.chart text{font-size:11px;fill:var(--dim)}
.chart text.ttl{font-size:12px;fill:var(--ink)}
.chart .grid{stroke:var(--line);stroke-width:1}
.chart .ln{fill:none;stroke-width:2;stroke-linejoin:round;stroke-linecap:round}
.legend i.dash{width:18px;height:0;border-radius:0;border-top:2px dashed var(--dim);vertical-align:middle}
.chart .cur{stroke:var(--dim);stroke-width:1}
.chart .pt{stroke:var(--card);stroke-width:2}
.tip{position:absolute;top:0;pointer-events:none;background:var(--card);border:1px solid var(--line);border-radius:8px;padding:6px 10px;font-size:13px;white-space:nowrap;box-shadow:0 2px 8px rgba(0,0,0,.18)}
.tip div:first-child{color:var(--dim);margin-bottom:2px}
input[type=file]{font:inherit;max-width:100%}
)rawliteral";

// Theme button in the header of every page: Auto (follow the system), Light or
// Dark, remembered per browser. Loaded in <head> so the page never flashes the
// wrong theme.
const char THEME_JS[] PROGMEM = R"rawliteral((()=>{
const NEXT={auto:'light',light:'dark',dark:'auto'},LABEL={auto:'◐ Auto',light:'☀ Light',dark:'☾ Dark'};
let t='auto';try{t=localStorage.getItem('theme')||'auto';}catch(e){}
if(!NEXT[t])t='auto';
const apply=()=>{if(t==='auto')document.documentElement.removeAttribute('data-theme');else document.documentElement.dataset.theme=t;
  const b=document.getElementById('theme');if(b){b.textContent=LABEL[t];b.title='Theme: '+t+'. Click for '+NEXT[t]+'.';b.setAttribute('aria-label',b.title);}};
apply();
addEventListener('DOMContentLoaded',()=>{apply();document.getElementById('theme').onclick=()=>{t=NEXT[t];try{localStorage.setItem('theme',t);}catch(e){}apply();};
  fetch('/api/name').then(r=>r.json()).then(n=>{if(n.default)return;const h=document.querySelector('header h1');
    if(h)h.textContent='Kiln Controller · '+n.name;document.title='Kiln Controller · '+n.name;}).catch(()=>{});});
})();
)rawliteral";

const char STATUS_HTML[] PROGMEM = R"rawliteral(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Kiln Controller</title>
<link rel="stylesheet" href="/style.css">
<script src="/theme.js"></script>
</head>
<body>
<header><h1>Kiln Controller</h1><nav><a class="on" href="/">Status</a><a href="/wifi">WiFi</a><a href="/mqtt">MQTT</a><button id="theme" type="button"></button></nav></header>
<main>
<section>
<h2>Kiln</h2>
<div class="tiles">
<div class="tile"><span>Outside</span><b class="dim" id="s0v">&ndash;</b><span id="s0n">&hellip;</span></div>
<div class="tile"><span>Kiln</span><b class="dim" id="s1v">&ndash;</b><span id="s1n">&hellip;</span></div>
<div class="tile"><span>Hotbox</span><b class="dim" id="s2v">&ndash;</b><span id="s2n">&hellip;</span></div>
<div class="tile"><span>Fans left</span><b class="dim" id="fl">Off</b><span id="fm">&hellip;</span></div>
<div class="tile"><span>Fans right</span><b class="dim" id="fr">Off</b><span id="fm2">&hellip;</span></div>
<div class="tile"><span>Mixing fans</span><b class="dim" id="fx">Off</b><span id="fm3">&hellip;</span></div>
<div class="tile"><span>Battery</span><b class="dim" id="bv">&ndash;</b><span id="bn">&hellip;</span></div>
<div class="tile"><span>Electronics box</span><b class="dim" id="xv">&ndash;</b><span id="xn">&hellip;</span></div>
</div>
<p class="dim" id="ctl"></p>
<p class="dim" id="dew"></p>
<p class="dim" id="night"></p>
<div id="nbar" hidden style="position:relative;height:10px;border-radius:5px;background:var(--line);margin:-4px 0 12px;max-width:520px" title="Tonight's budget: used (bar) and due so far (mark)"><div id="nused" style="height:100%;border-radius:5px;background:var(--ok)"></div><div id="ndue" style="position:absolute;top:-3px;width:2px;height:16px;background:var(--ink)"></div></div>
</section>
<section>
<h2>Fans</h2>
<div class="fanrow"><span>Vent fans left</span><b id="ml">&ndash;</b><input class="spd" type="number" min="1" max="100" step="5" data-bank="left" aria-label="Vent fans left speed in %" title="Speed in %"><div class="seg" data-bank="left"></div></div>
<div class="fanrow"><span>Vent fans right</span><b id="mr">&ndash;</b><input class="spd" type="number" min="1" max="100" step="5" data-bank="right" aria-label="Vent fans right speed in %" title="Speed in %"><div class="seg" data-bank="right"></div></div>
<div class="fanrow"><span>Mixing fans</span><b id="mx">&ndash;</b><input class="spd" type="number" min="1" max="100" step="5" data-bank="mix" aria-label="Mixing fans speed in %" title="Speed in %"><div class="seg" data-bank="mix"></div></div>
<p class="dim" id="fanhint"></p>
</section>
<section>
<h2>Network</h2>
<dl>
<dt>State</dt><dd id="state">&hellip;</dd>
<dt>WiFi</dt><dd id="ssid">&ndash;</dd>
<dt>Address</dt><dd id="ip">&ndash;</dd>
<dt>Signal</dt><dd id="rssi">&ndash;</dd>
<dt>Setup network</dt><dd id="ap">&ndash;</dd>
<dt>MQTT</dt><dd id="mq">&ndash;</dd>
</dl>
</section>
<section>
<h2>System</h2>
<dl>
<dt>Uptime</dt><dd id="uptime">&ndash;</dd>
<dt>Firmware</dt><dd id="fw">&ndash;</dd>
<dt>Free memory</dt><dd id="heap">&ndash;</dd>
</dl>
<div class="row"><button id="reboot">Restart controller</button><span id="msg" class="dim"></span></div>
<div class="row"><input type="file" id="fwfile" accept=".bin"><button id="fwgo">Update firmware</button><span id="fwmsg" class="dim"></span></div>
</section>
<section>
<h2>History</h2>
<div class="seg" id="ranges"></div>
<div class="legend" id="legend"></div>
<div class="chart" id="chart"></div>
</section>
</main>
<script>
const $=id=>document.getElementById(id);
// Water vapour in the air in g/m³ (Magnus formula), from °C and % RH.
const water=(t,rh)=>216.7*rh/100*6.112*Math.exp(17.62*t/(243.12+t))/(273.15+t);
// Dew point in °C, same Magnus constants as the firmware.
const dew=(t,rh)=>{const g=Math.log(Math.max(rh,0.1)/100)+17.62*t/(243.12+t);return 243.12*g/(17.62-g);};
const STATES={setup:['Waiting for WiFi setup','warn'],connecting:['Joining WiFi…','warn'],connected:['Connected','ok'],fallback:['WiFi unreachable, retrying','bad']};
function dur(s){const d=Math.floor(s/86400),h=Math.floor(s%86400/3600),m=Math.floor(s%3600/60);return (d?d+'d ':'')+(d||h?h+'h ':'')+m+'m '+(s%60)+'s';}
async function tick(){
  try{
    const s=await (await fetch('/api/status')).json(),w=s.wifi,st=STATES[w.state]||[w.state,''];
    $('state').textContent=st[0];$('state').className=st[1];
    $('ssid').textContent=w.ssid||w.saved||'Not configured';
    $('ip').textContent=w.ip?w.ip+' · '+w.hostname+'.local':'–';
    $('rssi').textContent=w.ip?w.rssi+' dBm':'–';
    $('ap').textContent=w.ap?w.apSsid+' ('+w.apIp+')':'Off';
    const MQ={off:['Off','dim'],waiting:['Waiting for WiFi','warn'],connecting:['Connecting…','warn'],connected:['Connected','ok'],error:['Not connected','bad']}[s.mqtt.state]||[s.mqtt.state,''];
    $('mq').textContent=MQ[0];$('mq').className=MQ[1];
    $('uptime').textContent=dur(s.uptime);
    $('fw').textContent=s.fw;
    $('heap').textContent=Math.round(s.heap/1024)+' kB';
    for(const [id,on] of [['fl',s.fans.left],['fr',s.fans.right],['fx',s.fans.mix]]){$(id).textContent=on?'On':'Off';$(id).className=on?'ok':'dim';}
    const c=s.control,M=s.fans.modes,auto=a=>a?'auto':'auto, log only',sub=(m,a)=>m==='auto'?auto(a):'forced '+m;
    $('fm').textContent=sub(M.left,c.auto);$('fm2').textContent=sub(M.right,c.auto);$('fm3').textContent=sub(M.mix,c.mixAuto);
    const dw=c.dew,SF={hotbox:'hotbox air, next to the inner roof',outside:'outside air',kiln:'kiln air'};
    $('dew').textContent=!dw?'':'Condensation '+(dw.burst?'likely, venting a burst to dry the air':dw.risk?'likely':'unlikely')+
      ': coldest surface about '+dw.surface.toFixed(1)+' °C (from the '+SF[dw.surfaceFrom]+'), kiln air dew point '+dw.dewPoint.toFixed(1)+' °C.';
    $('dew').className=dw&&dw.risk?'warn':'dim';
    const nt=c.night,ah=v=>v.toFixed(2)+' Ah';
    let ntx='',over=false;
    if(nt&&nt.frac<=0)ntx='Night budget off (night_frac 0): condensation bursts run whenever they are due.';
    else if(nt&&nt.day)ntx='Night budget: daytime, the panel has put in '+(nt.dayAh>=0?'+':'')+ah(nt.dayAh)+' net so far today; from dusk the night may take '+Math.round(nt.frac*100)+' % of the day\'s total (about '+ah(Math.max(0,nt.dayAh)*nt.frac)+' at this rate) or the charge above '+nt.socFloor+' %, whichever is more, spread over '+nt.hours+' h.';
    else if(nt&&nt.budget==null)ntx='Night budget: none yet, it is set at the first dusk after a power loss. Until then bursts run as before (the low-battery cutoff still applies).';
    else if(nt){
      over=nt.used>=nt.budget;
      const ahead=nt.used+(nt.burst||0)>nt.allowed;
      ntx='Night budget: '+ah(nt.used)+' of '+ah(nt.budget)+' used since dusk ('+(nt.fromSoc>nt.fromDay?'the charge above '+nt.socFloor+' % at dusk':Math.round(nt.frac*100)+' % of the day\'s '+(nt.dayAh>=0?'+':'')+ah(nt.dayAh))+'), '+ah(nt.allowed)+' due by now. '+
        (over?'Used up: no more condensation bursts tonight.':ahead?'The next burst waits until a whole one (about '+ah(nt.burst||0)+') is due.':'Within the pace: a burst can run when condensation calls for one.');
    }
    $('night').textContent=ntx;$('night').className=over?'warn':'dim';
    const showBar=!!(nt&&!nt.day&&nt.budget!=null&&nt.frac>0);$('nbar').hidden=!showBar;
    if(showBar){const B=Math.max(nt.budget,0.001);$('nused').style.width=Math.min(100,nt.used/B*100)+'%';$('ndue').style.left='calc('+Math.min(100,nt.allowed/B*100)+'% - 1px)';}
    for(const [id,b] of [['ml','left'],['mr','right'],['mx','mix']]){const on=s.fans[b];$(id).textContent=on?'On, '+s.fans.speed[b]+' %':'Off';$(id).className=on?'ok':'dim';}
    for(const i of document.querySelectorAll('input.spd'))if(document.activeElement!==i)i.value=s.fans.speed[i.dataset.bank];
    if(!fanBusy)for(const g of document.querySelectorAll('.fanrow .seg'))for(const b of g.children)b.className=b.dataset.m===M[g.dataset.bank]?'on':'';
    $('fanhint').textContent=(c.auto?'On auto the vent fans follow fan control. ':'Fan control is in log-only mode (fan_auto is 0), so the vent fans stay off on auto. ')+
      (c.mixAuto?'':'The mixing fans stay off on auto too (mix_auto is 0). ')+
      (c.speedAuto?'Automatic speed is on: on auto the vent fans run at '+c.ventSpeed+' % and the mixing fans at '+c.mixSpeed+' %, set from the battery voltage, so a number typed for them is overridden. ':'')+'Forced on or off overrides fan control, the hotbox limit and the low-battery cutoff (not the absolute limit bat_hard_v), and goes back to auto when the controller restarts. The number is the speed in % whenever that output runs; back on auto it returns to 100 % (or the automatic speed), as it does after a restart.';
    const burst=c.auto&&!c.want&&dw&&dw.burst;
    $('ctl').textContent='Fan control '+(burst?'is running the fans for a condensation burst. Without it they would be off: ':c.auto?(c.want?'is running the fans: ':'has the fans off: '):(c.want?'would run the fans: ':'would keep the fans off: '))+c.why+(c.waterGap==null?'':' (kiln holds '+c.waterGap.toFixed(1)+' g/m³ more water than the '+c.gapFrom+' air, '+(c.heatFrom==='hotbox'?'hotbox over kiln ':'kiln over outside ')+c.heatDt.toFixed(1)+' °C)')+'.';
    for(let i=0;i<3;i++){
      const r=s.sensors.list[i],v=$('s'+i+'v'),n=$('s'+i+'n');
      if(r&&r.ok){v.textContent=r.t.toFixed(1)+' °C';v.className='';n.textContent=r.rh.toFixed(0)+' % RH · '+water(r.t,r.rh).toFixed(1)+' g/m³'+'\ndew point '+dew(r.t,r.rh).toFixed(1)+' °C';}
      else{v.textContent='–';v.className='dim';n.textContent=r?'not detected':i===2?'needs multiplexer':'not detected';}
    }
    const b=s.battery;
    $('bv').textContent=b.ok?b.v.toFixed(2)+' V':'–';$('bv').className=b.ok?'':'dim';
    $('bn').textContent=(s.control.batteryLow?(b.ok?'low, fans on auto held off':'not detected, fans on auto held off'):b.ok?'OK':'not detected')+(b.ok&&b.a!=null?' · '+(b.a>0?'+':'')+b.a.toFixed(2)+' A '+(b.a>0.05?'charging':b.a<-0.05?'discharging':'idle'):'')+(b.ok&&b.soc!=null?' · about '+Math.round(b.soc)+' % charged':'');
    $('bn').style.color=s.control.batteryLow?'var(--bad)':'';
    const x=s.box;
    $('xv').textContent=x.ok?x.t.toFixed(1)+' °C':'–';$('xv').className=x.ok?'':'dim';
    $('xn').textContent=x.ok?x.rh.toFixed(0)+' % RH\ndew point '+dew(x.t,x.rh).toFixed(1)+' °C':'not detected';
  }catch(e){$('state').textContent='No response';$('state').className='bad';}
}
let fanBusy=false;
for(const g of document.querySelectorAll('.fanrow .seg')){
  for(const [m,label] of [['auto','Auto'],['on','On'],['off','Off']]){
    const b=document.createElement('button');b.textContent=label;b.dataset.m=m;
    b.onclick=async()=>{
      fanBusy=true;for(const o of g.children)o.className=o===b?'on':'';
      try{await fetch('/api/cmd',{method:'POST',body:new URLSearchParams({cmd:'fan '+g.dataset.bank+' '+m})});}catch(e){}
      setTimeout(()=>{fanBusy=false;tick();},400);
    };
    g.appendChild(b);
  }
}
for(const i of document.querySelectorAll('input.spd')){
  i.onchange=async()=>{
    const v=Math.round(+i.value);if(!(v>=1&&v<=100))return;
    try{await fetch('/api/cmd',{method:'POST',body:new URLSearchParams({cmd:'fan '+i.dataset.bank+' '+v})});}catch(e){}
    setTimeout(tick,400);
  };
}
tick();setInterval(tick,5000);
let armed=false;
$('reboot').onclick=async()=>{
  if(!armed){armed=true;$('reboot').textContent='Click again to restart';setTimeout(()=>{armed=false;$('reboot').textContent='Restart controller';},4000);return;}
  $('reboot').disabled=true;
  try{await fetch('/api/reboot',{method:'POST'});$('msg').textContent='Restarting…';}catch(e){$('msg').textContent='Restart request failed.';}
  setTimeout(()=>location.reload(),8000);
};

$('fwgo').onclick=()=>{
  const f=$('fwfile').files[0],m=$('fwmsg');
  if(!f){m.textContent='Choose a firmware.bin file first.';return;}
  const body=new FormData();body.append('firmware',f);
  const x=new XMLHttpRequest();
  $('fwgo').disabled=true;
  x.upload.onprogress=e=>{if(e.lengthComputable)m.textContent='Uploading '+Math.round(e.loaded/e.total*100)+'%';};
  x.onload=()=>{
    if(x.status===200){m.textContent='Updated. Restarting…';setTimeout(()=>location.reload(),10000);return;}
    let msg='Update failed.';try{msg='Update failed: '+JSON.parse(x.responseText).error;}catch(e){}
    m.textContent=msg;$('fwgo').disabled=false;
  };
  x.onerror=()=>{m.textContent='Upload failed: no response.';$('fwgo').disabled=false;};
  x.open('POST','/api/update');x.send(body);
};

// ---- History graph ----
// Temperature, humidity and water content get a panel each (different units,
// so no shared y-axis); the panels share the time axis and the per-sensor
// colours. Water content and dew point (dashed, on the temperature panel)
// are worked out here from temperature and humidity.
const RANGES=[['1h','1 h',600],['6h','6 h',3600],['12h','12 h',7200],['24h','24 h',14400],['3d','3 d',43200],['7d','7 d',86400],['30d','30 d',432000]];
const PANELS=[['Temperature (°C)',2],['Humidity (% RH)',5],['Water in air (g/m³)',1],['Battery (V)',0.5],['Fan speed (%)',100],['Battery current (A, + charging)',1]];
const FANS=[['Vent fans left','var(--s5)',false],['Vent fans right','var(--s5)',true],['Mixing fans','var(--s6)',false]];
const NS='http://www.w3.org/2000/svg';
const NAMES=['Outside','Kiln','Hotbox'];
let range='6h',hist=null,histAt=0;
try{range=localStorage.getItem('range')||range;}catch(e){}
if(!RANGES.some(r=>r[0]===range))range='6h';
function el(tag,attrs,parent,text){const e=document.createElementNS(NS,tag);for(const k in attrs)e.setAttribute(k,attrs[k]);if(text!=null)e.textContent=text;if(parent)parent.appendChild(e);return e;}
function ticks(lo,hi,n){const raw=(hi-lo)/n,p=Math.pow(10,Math.floor(Math.log10(raw))),m=raw/p,step=(m<1.5?1:m<3.5?2:m<7.5?5:10)*p,out=[];for(let v=Math.ceil(lo/step)*step;v<=hi+1e-9;v+=step)out.push(+v.toFixed(6));return out;}
function clock(t){return new Date(t).toLocaleTimeString([],{hour:'2-digit',minute:'2-digit'});}
function day(t){return new Date(t).toLocaleDateString([],{day:'numeric',month:'short'});}
function tickLabel(t,step){return step>=86400?day(t):step>=43200?new Date(t).toLocaleDateString([],{weekday:'short'})+' '+clock(t):clock(t);}
function draw(){
  const box=$('chart'),d=hist;
  box.textContent='';$('legend').textContent='';
  if(!d)return;
  const W=box.clientWidth,PH=150,ML=40,MR=10,MT=22,GAP=34,MB=22,PW=W-ML-MR;
  const n=d.data.length,span=d.points*d.interval,step=RANGES.find(r=>r[0]===range)[2];
  const ago=i=>d.age+(n-1-i)*d.interval,x=s=>ML+PW*(1-s/span);
  const val=(i,s,k)=>{if(ago(i)>span)return null;const r=d.data[i],t=r[s*2],rh=r[s*2+1];return k<2?r[s*2+k]:t==null||rh==null?null:k===2?water(t,rh):dew(t,rh);};
  const volt=i=>{if(ago(i)>span)return null;const v=d.data[i][6];return v==null?null:v;};
  const fan=(i,f)=>{if(ago(i)>span)return null;const v=d.data[i][7+f];return v==null?null:v;};
  const amp=i=>{if(ago(i)>span)return null;const v=d.data[i][10];return v==null?null:v;};
  const active=[0,1,2].filter(s=>d.data.some((r,i)=>val(i,s,0)!=null));
  // The battery, current and fan panels only show once there are readings for them in the period.
  const hasV=d.data.some((r,i)=>volt(i)!=null),hasF=d.data.some((r,i)=>fan(i,0)!=null),hasA=d.data.some((r,i)=>amp(i)!=null);
  const panels=[0,1,2].concat(hasV?[3]:[],hasA?[5]:[],hasF?[4]:[]).map(k=>PANELS[k]),NP=panels.length,H=MT+NP*PH+(NP-1)*GAP+MB;
  // The lines in panel k, as [colour, value at row i, dashed]. The temperature
  // panel also carries each sensor's dew point, dashed in the same colour.
  const lines=k=>k===5?[['var(--s4)',amp]]:k===4?FANS.map(([,col,dash],f)=>[col,i=>fan(i,f),dash]):k===3?[['var(--s4)',volt]]:active.map(s=>['var(--s'+(s+1)+')',i=>val(i,s,k)]).concat(
    k===0?active.map(s=>['var(--s'+(s+1)+')',i=>val(i,s,3),true]):[]);
  for(const s of active){const item=document.createElement('span'),sw=document.createElement('i');sw.style.background='var(--s'+(s+1)+')';item.append(sw,NAMES[s]);$('legend').appendChild(item);}
  if(active.length){const item=document.createElement('span'),sw=document.createElement('i');sw.className='dash';item.append(sw,'Dew point');$('legend').appendChild(item);}
  if(hasF)for(const [name,col,dash] of FANS){const item=document.createElement('span'),sw=document.createElement('i');if(dash){sw.className='dash';sw.style.borderTopColor=col;}else sw.style.background=col;item.append(sw,name);$('legend').appendChild(item);}
  const svg=el('svg',{width:W,height:H,viewBox:'0 0 '+W+' '+H,role:'img','aria-label':'Temperature, humidity, water content, battery voltage and current, and fan speed history'},box);
  // Time ticks on round local-time boundaries.
  const tz=new Date().getTimezoneOffset()*60000,t0=histAt-span*1000,xt=[];
  for(let t=Math.ceil((t0-tz)/(step*1000))*step*1000+tz;t<=histAt;t+=step*1000)xt.push(t);
  const ys=[];
  panels.forEach((pn,k)=>{
    const [title,minSpan]=pn,top=MT+k*(PH+GAP),L=lines(PANELS.indexOf(pn));
    let lo=Infinity,hi=-Infinity;
    for(let i=0;i<n;i++)for(const [,f] of L){const v=f(i);if(v!=null){lo=Math.min(lo,v);hi=Math.max(hi,v);}}
    if(lo>hi){lo=0;hi=1;}
    if(hi-lo<minSpan){const c=(hi+lo)/2;lo=c-minSpan/2;hi=c+minSpan/2;}
    const pad=(hi-lo)*.08;lo-=pad;hi+=pad;
    if(pn===PANELS[4]){lo=-4;hi=104;}  // fan speed: always 0-100 %
    const y=v=>top+PH*(1-(v-lo)/(hi-lo));ys.push(y);
    el('text',{x:0,y:top-8,class:'ttl'},svg,title);
    for(const v of ticks(lo,hi,4)){el('line',{x1:ML,x2:W-MR,y1:y(v),y2:y(v),class:'grid'},svg);el('text',{x:ML-6,y:y(v),dy:'.32em','text-anchor':'end'},svg,v);}
    for(const t of xt){const X=x((histAt-t)/1000);el('line',{x1:X,x2:X,y1:top+PH,y2:top+PH+4,class:'grid'},svg);if(k===NP-1)el('text',{x:X,y:top+PH+16,'text-anchor':'middle'},svg,tickLabel(t,step));}
    if(!L.length){el('text',{x:ML+PW/2,y:top+PH/2,'text-anchor':'middle'},svg,'No readings in this period yet');return;}
    for(const [col,f,dash] of L){
      let p='',run=0,last=null;
      const dot=()=>el('circle',{cx:last[0],cy:last[1],r:2,fill:col},svg);
      for(let i=0;i<n;i++){
        const v=f(i);
        if(v==null){if(run===1)dot();run=0;continue;}
        last=[x(ago(i)),y(v)];p+=(run?'L':'M')+last[0].toFixed(1)+' '+last[1].toFixed(1);run++;
      }
      if(run===1)dot();
      // Dew point lines are thinner, dashed and fainter than the temperature lines.
      if(p)el('path',dash?{d:p,class:'ln',stroke:col,'stroke-width':1.25,'stroke-dasharray':'4 4','stroke-linecap':'butt','stroke-opacity':0.75}:{d:p,class:'ln',stroke:col},svg);
    }
  });
  if(!active.length&&!hasV&&!hasF&&!hasA)return;
  // Hover: crosshair through every panel, a marker on each line and a tooltip.
  const hov=el('g',{},svg),tip=document.createElement('div');
  tip.className='tip';tip.hidden=true;box.appendChild(tip);
  const hide=()=>{hov.textContent='';tip.hidden=true;};
  const move=e=>{
    const px=e.clientX-box.getBoundingClientRect().left;
    const i=Math.max(0,Math.min(n-1,Math.round(n-1-((1-(px-ML)/PW)*span-d.age)/d.interval)));
    if(ago(i)>span){hide();return;}
    const X=x(ago(i)),t=histAt-ago(i)*1000;
    hov.textContent='';tip.textContent='';
    panels.forEach((p,k)=>{
      const top=MT+k*(PH+GAP);
      el('line',{x1:X,x2:X,y1:top,y2:top+PH,class:'cur'},hov);
      for(const [col,f,dash] of lines(PANELS.indexOf(p))){const v=f(i);if(v!=null&&!dash)el('circle',{cx:X,cy:ys[k](v),r:4,class:'pt',fill:col},hov);}
    });
    const head=document.createElement('div');head.textContent=(span>86400?day(t)+' ':'')+clock(t);tip.appendChild(head);
    for(const s of active){
      const row=document.createElement('div'),sw=document.createElement('i'),a=val(i,s,0),b=val(i,s,1),c=val(i,s,2);
      sw.style.background='var(--s'+(s+1)+')';
      row.append(sw,NAMES[s]+': '+(a==null?'no reading':a.toFixed(1)+' °C, '+b.toFixed(0)+' % RH, '+c.toFixed(1)+' g/m³, dew point '+val(i,s,3).toFixed(1)+' °C'));
      tip.appendChild(row);
    }
    if(hasV||hasA){
      const row=document.createElement('div'),sw=document.createElement('i'),v=volt(i);
      sw.style.background='var(--s4)';
      const a=amp(i);
      row.append(sw,'Battery: '+(v==null?'no reading':v.toFixed(2)+' V')+(a==null?'':', '+(a>0?'+':'')+a.toFixed(2)+' A'));
      tip.appendChild(row);
    }
    if(hasF){
      const row=document.createElement('div'),sw=document.createElement('i'),sp=f=>{const v=fan(i,f);return v==null?'–':v?v+' %':'off';};
      sw.style.background='var(--s5)';
      row.append(sw,'Fans: left '+sp(0)+', right '+sp(1)+', mixing '+sp(2));
      tip.appendChild(row);
    }
    tip.hidden=false;
    const tw=tip.offsetWidth;tip.style.left=Math.max(0,X+12+tw>W?X-12-tw:X+12)+'px';
  };
  const hit=el('rect',{x:ML,y:MT,width:PW,height:NP*PH+(NP-1)*GAP,fill:'transparent'},svg);
  hit.addEventListener('pointermove',move);hit.addEventListener('pointerdown',move);hit.addEventListener('pointerleave',hide);
}
async function loadHist(){
  try{hist=await (await fetch('/api/history?range='+range)).json();histAt=Date.now();draw();}catch(e){}
}
for(const [id,label] of RANGES){
  const b=document.createElement('button');
  b.textContent=label;b.className=id===range?'on':'';
  b.onclick=()=>{range=id;try{localStorage.setItem('range',id);}catch(e){}for(const o of $('ranges').children)o.className=o===b?'on':'';loadHist();};
  $('ranges').appendChild(b);
}
loadHist();setInterval(loadHist,60000);
let rz;addEventListener('resize',()=>{clearTimeout(rz);rz=setTimeout(draw,150);});
</script>
</body>
</html>
)rawliteral";

const char WIFI_HTML[] PROGMEM = R"rawliteral(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Kiln Controller</title>
<link rel="stylesheet" href="/style.css">
<script src="/theme.js"></script>
</head>
<body>
<header><h1>Kiln Controller</h1><nav><a href="/">Status</a><a class="on" href="/wifi">WiFi</a><a href="/mqtt">MQTT</a><button id="theme" type="button"></button></nav></header>
<main>
<section id="done" hidden>
<h2>Saved</h2>
<p>The controller is restarting and will join <b id="joined"></b>.</p>
<p>Reconnect this device to that WiFi, then open <b id="host">http://kiln.local</b>.</p>
<p class="dim">The setup network stays up for 10 minutes after every restart, and for as long as the controller cannot join.</p>
</section>
<section id="form">
<h2>Join a WiFi network</h2>
<p class="dim" id="current"></p>
<p class="dim">Networks the controller can see from where it is now:</p>
<ul class="nets" id="nets"><li class="dim">Scanning&hellip;</li></ul>
<div class="row"><button id="rescan">Scan again</button></div>
<label for="ssid">Network name</label>
<input id="ssid" type="text" maxlength="32" autocapitalize="none" autocorrect="off" spellcheck="false">
<label for="pass">Password</label>
<input id="pass" type="password" maxlength="63" autocapitalize="none" autocorrect="off" spellcheck="false">
<div class="row"><label style="margin:0"><input id="show" type="checkbox"> Show password</label></div>
<div class="row"><button class="primary" id="save">Save and connect</button><span id="msg" class="bad"></span></div>
</section>
<section id="naming">
<h2>Controller name</h2>
<p class="dim">Tells this controller apart from others: it is reached at <b>http://<span id="nhost">kiln</span>.local</b>, and it is the MQTT base topic and Home Assistant device name unless set on the MQTT page. Lowercase letters, digits and hyphens. Saving restarts the controller.</p>
<label for="name">Name</label>
<input id="name" type="text" maxlength="24" placeholder="kiln" autocapitalize="none" autocorrect="off" spellcheck="false">
<div class="row"><button id="savename">Save name</button><span id="nmsg" class="bad"></span></div>
</section>
<section id="forget">
<h2>Forget WiFi</h2>
<p class="dim">Clears the saved network and restarts into setup mode. Holding the reset button for 5 seconds does the same.</p>
<div class="row"><button id="reset">Forget WiFi</button></div>
</section>
</main>
<script>
const $=id=>document.getElementById(id);
function bars(r){return r>=-60?'Strong':r>=-72?'Good':r>=-82?'Weak':'Very weak';}
function show(list){
  const best={};
  for(const n of list){if(n.ssid&&(!best[n.ssid]||n.rssi>best[n.ssid].rssi))best[n.ssid]=n;}
  const nets=Object.values(best).sort((a,b)=>b.rssi-a.rssi),ul=$('nets');
  ul.textContent='';
  if(!nets.length){const li=document.createElement('li');li.className='dim';li.textContent='No networks found.';ul.appendChild(li);return;}
  for(const n of nets){
    const li=document.createElement('li'),a=document.createElement('span'),b=document.createElement('small');
    a.textContent=n.ssid;b.textContent=bars(n.rssi)+' · '+n.rssi+' dBm'+(n.open?' · open':'');
    li.append(a,b);li.onclick=()=>{$('ssid').value=n.ssid;$('pass').value='';$('pass').focus();};
    ul.appendChild(li);
  }
}
async function scan(tries){
  $('rescan').disabled=true;
  try{
    const r=await fetch('/api/scan');
    if(r.status===200){show((await r.json()).networks);$('rescan').disabled=false;return;}
  }catch(e){}
  if(tries>0){setTimeout(()=>scan(tries-1),1500);return;}
  $('nets').innerHTML='<li class="dim">Scan failed. Type the network name below.</li>';
  $('rescan').disabled=false;
}
$('rescan').onclick=()=>{$('nets').innerHTML='<li class="dim">Scanning&hellip;</li>';scan(12);};
$('show').onchange=e=>{$('pass').type=e.target.checked?'text':'password';};
$('save').onclick=async()=>{
  const ssid=$('ssid').value,pass=$('pass').value;
  $('msg').textContent='';
  if(!ssid){$('msg').textContent='Enter a network name.';return;}
  $('save').disabled=true;
  try{
    const r=await fetch('/api/wifi',{method:'POST',body:new URLSearchParams({ssid,pass})});
    const j=await r.json();
    if(!r.ok){$('msg').textContent=j.error||'Could not save.';$('save').disabled=false;return;}
    $('joined').textContent=ssid;$('done').hidden=false;$('form').hidden=true;$('forget').hidden=true;
  }catch(e){$('msg').textContent='No response from the controller.';$('save').disabled=false;}
};
let armed=false;
$('reset').onclick=async()=>{
  if(!armed){armed=true;$('reset').textContent='Click again to forget WiFi';setTimeout(()=>{armed=false;$('reset').textContent='Forget WiFi';},4000);return;}
  $('reset').disabled=true;
  try{await fetch('/api/reset',{method:'POST'});$('reset').textContent='Restarting into setup mode…';}catch(e){$('reset').textContent='Request failed';}
};
$('savename').onclick=async()=>{
  const name=$('name').value.trim().toLowerCase();
  $('nmsg').textContent='';$('nmsg').className='bad';
  $('savename').disabled=true;
  try{
    const r=await fetch('/api/name',{method:'POST',body:new URLSearchParams({name})});
    const j=await r.json();
    if(!r.ok){$('nmsg').textContent=j.error||'Could not save.';$('savename').disabled=false;return;}
    $('nmsg').className='dim';
    $('nmsg').textContent=j.restart?'Saved. Restarting; it will be at http://'+name+'.local in a moment.':'No change.';
    if(!j.restart)$('savename').disabled=false;
  }catch(e){$('nmsg').textContent='No response from the controller.';$('savename').disabled=false;}
};
fetch('/api/status').then(r=>r.json()).then(s=>{
  const w=s.wifi;
  $('name').value=w.hostname;$('nhost').textContent=w.hostname;$('host').textContent='http://'+w.hostname+'.local';
  $('current').textContent=w.ip?'Currently connected to '+w.ssid+'.':w.saved?'Saved network '+w.saved+' is not reachable.':'No network saved yet.';
  if(!w.saved)$('forget').hidden=true;
}).catch(()=>{});
scan(12);
</script>
</body>
</html>
)rawliteral";

const char MQTT_HTML[] PROGMEM = R"rawliteral(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Kiln Controller</title>
<link rel="stylesheet" href="/style.css">
<script src="/theme.js"></script>
</head>
<body>
<header><h1>Kiln Controller</h1><nav><a href="/">Status</a><a href="/wifi">WiFi</a><a class="on" href="/mqtt">MQTT</a><button id="theme" type="button"></button></nav></header>
<main>
<section>
<h2>Connection</h2>
<dl>
<dt>State</dt><dd id="state">&hellip;</dd>
<dt>Messages sent</dt><dd id="sent">&ndash;</dd>
<dt>Device id</dt><dd id="node">&ndash;</dd>
</dl>
</section>
<section>
<h2>MQTT broker</h2>
<p class="dim">Publishes readings and fan state to your Home Assistant MQTT broker. Home Assistant finds the controller by itself as a device called Kiln Controller.</p>
<div class="row"><label style="margin:0"><input id="enabled" type="checkbox"> Publish to MQTT</label></div>
<label for="host">Broker address</label>
<input id="host" type="text" maxlength="64" placeholder="192.168.2.10 or homeassistant.local" autocapitalize="none" autocorrect="off" spellcheck="false">
<label for="port">Port</label>
<input id="port" type="text" inputmode="numeric" maxlength="5" placeholder="1883">
<label for="user">User name</label>
<input id="user" type="text" maxlength="64" placeholder="leave empty if the broker needs no login" autocapitalize="none" autocorrect="off" spellcheck="false">
<label for="pass">Password</label>
<input id="pass" type="password" maxlength="64" autocapitalize="none" autocorrect="off" spellcheck="false">
<details style="margin-top:14px">
<summary class="dim">Topics</summary>
<label for="base">Base topic</label>
<input id="base" type="text" maxlength="64" placeholder="the controller name" autocapitalize="none" autocorrect="off" spellcheck="false">
<label for="prefix">Home Assistant discovery prefix</label>
<input id="prefix" type="text" maxlength="64" placeholder="homeassistant" autocapitalize="none" autocorrect="off" spellcheck="false">
<p class="dim">Readings go to <b id="tstate">kiln/state</b>. Leave the discovery prefix as it is unless you changed it in Home Assistant.</p>
</details>
<div class="row"><button class="primary" id="save">Save</button><span id="msg"></span></div>
</section>
</main>
<script>
const $=id=>document.getElementById(id);
const STATES={off:['Off','dim'],waiting:['Waiting for WiFi','warn'],connecting:['Connecting…','warn'],connected:['Connected','ok'],error:['Not connected','bad']};
let loaded=false;
async function tick(){
  try{
    const m=await (await fetch('/api/mqtt')).json(),st=STATES[m.state]||[m.state,''];
    $('state').textContent=st[0]+(m.state==='connected'?' to '+m.host+':'+m.port:m.detail?': '+m.detail:'');
    $('state').className=st[1];
    $('sent').textContent=m.published;
    $('node').textContent=m.node;
    if(!loaded){
      loaded=true;
      $('enabled').checked=m.enabled;$('host').value=m.host;$('port').value=m.port;$('user').value=m.user;
      $('pass').placeholder=m.hasPass?'saved; leave empty to keep it':'';
      $('base').value=m.base;$('prefix').value=m.prefix;$('tstate').textContent=m.base+'/state';
    }
  }catch(e){$('state').textContent='No response';$('state').className='bad';}
}
$('base').oninput=()=>{$('tstate').textContent=($('base').value||'kiln')+'/state';};
$('save').onclick=async()=>{
  const m=$('msg');m.textContent='';m.className='';
  $('save').disabled=true;
  const body=new URLSearchParams({enabled:$('enabled').checked?'1':'0',host:$('host').value,port:$('port').value,user:$('user').value,pass:$('pass').value,base:$('base').value,prefix:$('prefix').value});
  try{
    const r=await fetch('/api/mqtt',{method:'POST',body}),j=await r.json();
    if(r.ok){m.textContent='Saved.';m.className='ok';$('pass').value='';loaded=false;setTimeout(tick,300);}
    else{m.textContent=j.error||'Could not save.';m.className='bad';}
  }catch(e){m.textContent='No response from the controller.';m.className='bad';}
  $('save').disabled=false;
};
tick();setInterval(tick,3000);
</script>
</body>
</html>
)rawliteral";
