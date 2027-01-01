// Generated from controller.html
#pragma once
const char PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no,viewport-fit=cover">
<title>Drone hover controller</title>
<style>
:root{color-scheme:dark;--bg:#1c2530;--pad:#2a3644;--ink:#eef3f7;--mute:#93a4b5;--go:#37c2a8;--stop:#ff6a2b}
*{box-sizing:border-box;margin:0;user-select:none;-webkit-user-select:none}
html,body{height:100%;overflow:hidden}
body{background:var(--bg);color:var(--ink);font:15px system-ui,sans-serif;display:flex;flex-direction:column;padding:8px max(12px,env(safe-area-inset-left))}
header{display:flex;justify-content:space-between;align-items:center;gap:8px}
#pct{font-size:30px;font-weight:700;font-variant-numeric:tabular-nums}
#bar{height:6px;background:var(--pad);margin:4px 0}
#fill{height:100%;width:0;background:var(--go)}
#st{text-align:center;color:var(--mute);min-height:24px;padding:4px}
#controls{flex:1;min-height:0;display:flex;justify-content:center;align-items:center;gap:36px}
#throttleBox{display:flex;flex-direction:column;align-items:center;gap:8px;color:var(--mute)}
#sliderRow{height:min(68vh,480px);display:flex;flex-direction:column;align-items:center;justify-content:space-between}
#throttle{writing-mode:vertical-lr;direction:rtl;width:48px;height:min(58vh,420px);accent-color:var(--go);touch-action:none}
#bench{font-size:12px;text-align:center;max-width:145px}
.buttons{display:flex;flex-direction:column;gap:12px}
button{font:inherit;font-weight:700;border:0;border-radius:8px;padding:12px 16px;background:var(--pad);color:var(--ink)}
#arm{background:var(--go);color:var(--bg)}
#stop{background:var(--stop);color:var(--bg);font-size:18px}
#pidShade{display:none;position:fixed;inset:0;z-index:5;background:#000a;align-items:center;justify-content:center;padding:16px}
#pidPanel{width:min(92vw,420px);max-height:88vh;overflow:auto;background:var(--bg);border:1px solid var(--mute);border-radius:12px;padding:16px}
#pidHead{display:flex;justify-content:space-between;align-items:center;margin-bottom:12px}
#pidRows{display:grid;gap:14px}
.pid-row{display:grid;grid-template-columns:24px 1fr 58px;align-items:center;gap:8px}
.pid-row input{width:100%;accent-color:var(--go);touch-action:pan-y}
.pid-value{text-align:right;font-variant-numeric:tabular-nums}
#pidHint{color:var(--mute);font-size:13px;margin:10px 0}
.pid-actions{display:flex;justify-content:space-between;gap:10px;margin-top:14px}
button:disabled,input:disabled{opacity:.45}
</style></head><body>
<header>
  <div><span id="pct">--%</span> <span id="volt"></span></div>
  <div id="ang"></div>
  <div><button id="cal">Calibrate</button> <button id="pid">PID</button></div>
</header>
<div id="bar"><div id="fill"></div></div>
<div id="st">Connecting</div>
<main id="controls">
  <div id="throttleBox">
    <div id="sliderRow">
      <span>FULL</span>
      <input id="throttle" type="range" min="0" max="1000" value="0" aria-label="Throttle">
      <span>OFF</span>
    </div>
    <div id="bench">Bench hover reference: about 80%</div>
  </div>
  <div class="buttons">
    <button id="arm">ARM</button>
    <button id="stop">STOP</button>
  </div>
</main>
<div id="pidShade">
  <section id="pidPanel" role="dialog" aria-modal="true" aria-labelledby="pidTitle">
    <div id="pidHead"><strong id="pidTitle">PID adjuster</strong><button id="closePid">Close</button></div>
    <div id="pidRows">
      <label class="pid-row">P<input id="kp" type="range" min="0" max="1" step="0.01"><span class="pid-value" id="kpValue"></span></label>
      <label class="pid-row">I<input id="ki" type="range" min="0" max="0.5" step="0.01"><span class="pid-value" id="kiValue"></span></label>
      <label class="pid-row">D<input id="kd" type="range" min="0" max="0.02" step="0.001"><span class="pid-value" id="kdValue"></span></label>
    </div>
    <p id="pidHint">Adjustments apply only while disarmed. Save to keep them after restart.</p>
    <div class="pid-actions"><button id="pidDefaults">Defaults</button><button id="savePid">Save PID</button></div>
  </section>
</div>
<script>
const $=id=>document.getElementById(id);
let ws,thr=0,armed=false,seen=0,pidReady=false;
const send=s=>{if(ws&&ws.readyState===1)ws.send(s)};
function zeroThrottle(){thr=0;$('throttle').value='0'}
$('throttle').oninput=()=>{thr=Number($('throttle').value)};
const pidInputs=[$('kp'),$('ki'),$('kd')];
const pidValues=[$('kpValue'),$('kiValue'),$('kdValue')];
function showPidValues(){
  pidValues[0].textContent=Number(pidInputs[0].value).toFixed(2);
  pidValues[1].textContent=Number(pidInputs[1].value).toFixed(2);
  pidValues[2].textContent=Number(pidInputs[2].value).toFixed(3);
}
function setPidEnabled(enabled){
  pidInputs.forEach(input=>input.disabled=!enabled);
  $('savePid').disabled=!enabled;
  $('pidDefaults').disabled=!enabled;
}
function sendPid(){send(`P,${pidInputs[0].value},${pidInputs[1].value},${pidInputs[2].value}`)}
pidInputs.forEach(input=>input.oninput=()=>{showPidValues();if(pidReady&&!armed)sendPid()});
function connect(){
  ws=new WebSocket('ws://'+location.hostname+':81/');
  ws.onopen=()=>{seen=Date.now()};
  ws.onclose=()=>{$('st').textContent='Disconnected, retrying';armed=false;zeroThrottle();setTimeout(connect,1000)};
  ws.onmessage=e=>{
    const d=e.data.split('|');seen=Date.now();
    $('volt').textContent=d[0]+' V';$('pct').textContent=d[1]+'%';
    $('fill').style.width=d[1]+'%';$('fill').style.background=d[1]<20?'var(--stop)':'var(--go)';
    const now=d[2]==='1';if(armed&&!now)zeroThrottle();armed=now;
    if(!pidReady){
      pidInputs[0].value=d[5];pidInputs[1].value=d[6];pidInputs[2].value=d[7];
      pidReady=true;showPidValues();
    }
    setPidEnabled(pidReady&&!armed);
    $('ang').textContent='Roll '+d[3]+'°, pitch '+d[4]+'°';
    $('st').textContent=d[1]<15?d[8]+'. Battery low, land now':d[8];
  };
}
connect();
setInterval(()=>{send(`C,${thr},0,0,0`);if(Date.now()-seen>1000)$('st').textContent='No data from drone'},50);
$('arm').onclick=()=>{setPidEnabled(false);$('pidShade').style.display='none';zeroThrottle();send('C,0,0,0,0');send('A')};
$('stop').onpointerdown=()=>{send('D');zeroThrottle()};
$('cal').onclick=()=>send('L');
$('pid').onclick=()=>{$('pidShade').style.display='flex';setPidEnabled(pidReady&&!armed)};
$('closePid').onclick=()=>{$('pidShade').style.display='none'};
$('pidShade').onclick=e=>{if(e.target===$('pidShade'))$('pidShade').style.display='none'};
$('savePid').onclick=()=>{if(pidReady&&!armed){sendPid();send('S')}};
$('pidDefaults').onclick=()=>{
  if(pidReady&&!armed){
    pidInputs[0].value='0.30';pidInputs[1].value='0.20';pidInputs[2].value='0.005';
    showPidValues();sendPid();
  }
};
document.addEventListener('visibilitychange',()=>{if(document.hidden){send('D');zeroThrottle()}});
</script></body></html>
)HTML";