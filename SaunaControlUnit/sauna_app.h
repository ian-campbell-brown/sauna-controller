#pragma once

const char INDEX_HTML[] = R"SAUNA_HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="apple-mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-status-bar-style" content="black-translucent">
<meta name="apple-mobile-web-app-title" content="Sauna">
<link rel="apple-touch-icon" href="data:image/svg+xml,<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 100 100'><rect width='100' height='100' fill='%23111'/><text y='82' x='50' text-anchor='middle' font-size='72'>&#x1F525;</text></svg>">
<link rel="manifest" href="/manifest.json">
<title>Sauna</title>
<style>
*{box-sizing:border-box;margin:0;padding:0}
body{
  background:#111;color:#B38660;
  font-family:-apple-system,BlinkMacSystemFont,sans-serif;
  min-height:100dvh;
  display:flex;flex-direction:column;align-items:center;justify-content:center;
  padding:calc(env(safe-area-inset-top,20px) + 16px) 24px calc(env(safe-area-inset-bottom,16px) + 16px);
  gap:40px;
  -webkit-tap-highlight-color:transparent;
  user-select:none
}
#state{
  font-size:48px;font-weight:200;letter-spacing:4px;
  text-align:center;min-height:60px;line-height:1.1
}
#state.on{color:#FF7043}
#state.delay{color:#FFD54F}
#state.off{color:#3A3A3A}
#temps{
  font-size:26px;text-align:center;
  color:#7A5A3A;letter-spacing:1px
}
#temps span{color:#B38660}
#timer-row{display:flex;align-items:center;gap:20px}
.step{
  width:64px;height:64px;border-radius:50%;
  border:1.5px solid #B38660;background:transparent;color:#B38660;
  font-size:30px;cursor:pointer;-webkit-appearance:none;
  display:flex;align-items:center;justify-content:center;
  line-height:1
}
.step:active{background:rgba(179,134,96,0.15)}
#mins{width:120px;text-align:center;font-size:22px;letter-spacing:1px}
#act{
  width:200px;height:60px;border-radius:30px;border:none;
  font-size:18px;font-weight:600;letter-spacing:.5px;
  cursor:pointer;-webkit-appearance:none
}
#act.go{background:#2E7D32;color:#fff}
#act.stop{background:#B71C1C;color:#fff}
#act:disabled{background:#1E1E1E;color:#333;cursor:default}
#act:not(:disabled):active{opacity:.75}
</style>
</head>
<body>
<div id="state" class="off">&#8212;</div>
<div id="temps"><span id="tc">&#8212;</span>&deg; &rarr; <span id="sp">&#8212;</span>&deg;</div>
<div id="timer-row">
  <button class="step" onclick="adj(-30)">&#8722;</button>
  <div id="mins">60 min</div>
  <button class="step" onclick="adj(30)">+</button>
</div>
<button id="act" onclick="doAct()" disabled>Start</button>
<script>
var sel=60,st='unknown';
function p2(n){return n<10?'0'+n:''+n}
function fmtS(s){var h=s/3600|0,m=s%3600/60|0,ss=s%60;return h?h+':'+p2(m)+':'+p2(ss):p2(m)+':'+p2(ss)}
function adj(d){sel=Math.max(0,Math.min(180,sel+d));document.getElementById('mins').textContent=sel+' min';syncBtn()}
function syncBtn(){
  var b=document.getElementById('act');
  if(st==='on'||st==='delay'){b.textContent='Cancel';b.className='stop';b.disabled=false}
  else{b.textContent='Start';b.className=sel>0?'go':'';b.disabled=sel===0}
}
function applyStatus(d){
  st=d.state;
  var el=document.getElementById('state');
  el.className=st;
  if(st==='on')      el.textContent='ON  '+fmtS(d.secs);
  else if(st==='delay') el.textContent='DELAY  '+fmtS(d.secs);
  else               el.textContent='OFF';
  document.getElementById('tc').textContent=d.tempC;
  document.getElementById('sp').textContent=d.setpointC;
  document.getElementById('timer-row').style.display=st==='on'?'none':'flex';
  syncBtn();
}
async function poll(){
  try{
    var r=await fetch('/status');
    if(r.ok) applyStatus(await r.json());
  }catch(e){
    document.getElementById('state').className='off';
    st='unknown';syncBtn();
  }
}
async function doAct(){
  var b=document.getElementById('act');b.disabled=true;
  try{
    var mins=(st==='on'||st==='delay')?0:sel;
    await fetch('/timer?minutes='+mins,{method:'POST'});
    await poll();
  }finally{b.disabled=false}
}
syncBtn();poll();setInterval(poll,5000);
</script>
</body>
</html>
)SAUNA_HTML";

const char MANIFEST_JSON[] = R"SAUNA_JSON({
  "name": "Sauna",
  "short_name": "Sauna",
  "start_url": "/",
  "display": "standalone",
  "background_color": "#111111",
  "theme_color": "#111111"
})SAUNA_JSON";
