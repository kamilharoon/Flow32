#pragma once
#include <Arduino.h>

// Self-contained page: no external files, works offline.
const char PAGE_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>flow32</title>
<style>
:root{color-scheme:light dark;--bg:#eef2f4;--fg:#101820;--mute:#5b6b76;--line:#cdd7dd;--bar:#1f6f8b}
@media(prefers-color-scheme:dark){:root{--bg:#0d1418;--fg:#e4f1f7;--mute:#86a0ae;--line:#22323b;--bar:#8fd8f2}}
*{box-sizing:border-box}
body{margin:0 auto;padding:20px;max-width:560px;background:var(--bg);color:var(--fg);font:15px/1.5 system-ui,sans-serif}
h1{font-size:18px;margin:0 0 16px}h2{font-size:15px;margin:32px 0 10px}
.screen{background:#000;color:#bfeaff;border-radius:10px;padding:20px;font-family:ui-monospace,monospace}
.screen b{display:block;font-size:52px;line-height:1.1;font-weight:700}
.row{display:flex;justify-content:space-between;gap:8px;padding:8px 0;border-bottom:1px solid var(--line)}
.row span:last-child{text-align:right;color:var(--mute)}
.chart{display:flex;align-items:flex-end;gap:3px;height:110px;border-bottom:1px solid var(--line)}
.chart i{flex:1;background:var(--bar);min-height:0;border-radius:2px 2px 0 0}
.axis{display:flex;justify-content:space-between;color:var(--mute);font-size:12px}
.meter{height:6px;background:var(--line);margin:2px 0 10px}.meter i{display:block;height:6px;background:var(--bar)}
a{color:var(--bar)}p{color:var(--mute)}
</style></head><body>
<h1>flow32</h1>
<div class="screen">Focused today<b id="today">--</b><span id="streak"></span></div>
<div class="row"><span>Last 7 days</span><span id="week"></span></div>
<div class="row"><span>All time</span><span id="all"></span></div>
<div class="row"><span>Sessions finished</span><span id="rate"></span></div>
<div class="row"><span>Average session</span><span id="avg"></span></div>
<h2>Last 14 days</h2><div class="chart" id="days"></div><div class="axis"><span id="from"></span><span>Today</span></div>
<h2>When you focus</h2><div class="chart" id="hours"></div><div class="axis"><span>00:00</span><span>12:00</span><span>23:00</span></div>
<h2>By preset</h2><div id="presets"></div>
<h2>Recent sessions</h2><div id="list"></div>
<p><a href="/export.csv" download>Download CSV</a></p>
<p id="msg"></p>
<script>
const $=id=>document.getElementById(id), N=['Spark','Flow','Deep Dive'];
const dur=s=>{const m=Math.round(s/60);return m<60?m+'m':Math.floor(m/60)+'h '+m%60+'m'};
const key=d=>d.getFullYear()+'-'+d.getMonth()+'-'+d.getDate();
const back=n=>{const d=new Date();d.setHours(12,0,0,0);d.setDate(d.getDate()-n);return d};
function bars(el,vals,tips){const top=Math.max(...vals,1);
 el.innerHTML=vals.map((v,i)=>`<i style="height:${v/top*100}%" title="${tips[i]}: ${dur(v)}"></i>`).join('')}
async function load(){
 try{
  await fetch('/api/time?epoch='+Math.floor(Date.now()/1000),{method:'POST'});
  const {sessions:S}=await (await fetch('/api/data')).json();
  const byDay={},hours=Array(24).fill(0),pre=[0,0,0];let total=0,done=0;
  for(const [t,sec,p,,ok,sy] of S){total+=sec;done+=ok;pre[p]+=sec;
   if(sy){const d=new Date(t*1000);byDay[key(d)]=(byDay[key(d)]||0)+sec;hours[d.getHours()]+=sec}}
  const day=n=>byDay[key(back(n))]||0;
  $('today').textContent=dur(day(0));
  let streak=0,i=day(0)?0:1;while(day(i)){streak++;i++}
  $('streak').textContent=streak?streak+'-day streak':'Start a session to begin a streak';
  let w=0;for(let k=0;k<7;k++)w+=day(k);
  $('week').textContent=dur(w);
  $('all').textContent=dur(total)+' in '+S.length+' sessions';
  $('rate').textContent=S.length?Math.round(done/S.length*100)+'%':'-';
  $('avg').textContent=S.length?dur(total/S.length):'-';
  const last=[...Array(14).keys()].reverse();
  bars($('days'),last.map(day),last.map(n=>back(n).toLocaleDateString()));
  $('from').textContent=back(13).toLocaleDateString();
  bars($('hours'),hours,hours.map((_,h)=>h+':00'));
  const max=Math.max(...pre,1);
  $('presets').innerHTML=N.map((n,i)=>`<div>${n}: ${dur(pre[i])}</div><div class="meter"><i style="width:${pre[i]/max*100}%"></i></div>`).join('');
  $('list').innerHTML=S.slice(-20).reverse().map(([t,sec,p,pa,ok,sy])=>
   `<div class="row"><span>${sy?new Date(t*1000).toLocaleString([], {dateStyle:'medium',timeStyle:'short'}):'Undated'}</span>`+
   `<span>${N[p]}, ${dur(sec)}${ok?'':', ended early'}${pa?', paused '+pa+'x':''}</span></div>`).join('')
   ||'<p>No sessions yet. Finish one on your flow32, then reload.</p>';
 }catch(e){$('msg').textContent='Could not reach the device. Check that Web portal is still open, then reload.'}
}
load();
</script></body></html>)HTML";
