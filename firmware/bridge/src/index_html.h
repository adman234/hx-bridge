#pragma once
// The phone page. Model and parameter names come from /catalog.json (uploaded from the PC);
// without it the page still works with numbered models and parameters.
static const char INDEX_HTML[] = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="theme-color" content="#101114">
<title>HX Bridge</title>
<style>
:root{--bg:#101114;--panel:#1a1c21;--panel2:#22252c;--line:#2d3139;--text:#e8e9ec;--dim:#8b909a;--acc:#4fb3ff;--ok:#3ecf6e;--bad:#ff5d5d;--r:14px}
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
html,body{margin:0;background:var(--bg);color:var(--text);font:15px/1.35 system-ui,-apple-system,Segoe UI,Roboto,sans-serif}
body{padding:0 0 calc(24px + env(safe-area-inset-bottom))}
button{font:inherit;color:inherit;background:none;border:0;padding:0;cursor:pointer}
header{position:sticky;top:0;z-index:5;background:rgba(16,17,20,.92);backdrop-filter:blur(10px);padding:calc(10px + env(safe-area-inset-top)) 14px 10px;display:flex;align-items:center;gap:10px;border-bottom:1px solid var(--line)}
.dot{width:10px;height:10px;border-radius:50%;background:var(--bad);flex:none;box-shadow:0 0 8px currentColor}
.dot.ok{background:var(--ok)}.dot.warn{background:#f5b942}
header .t{font-weight:600;letter-spacing:.3px;flex:1;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
header .t small{color:var(--dim);font-weight:400;margin-left:6px}
.iconbtn{width:36px;height:36px;border-radius:10px;display:grid;place-items:center;background:var(--panel)}
main{padding:12px;max-width:760px;margin:0 auto;display:flex;flex-direction:column;gap:12px}
.card{background:var(--panel);border-radius:var(--r);padding:14px}
.preset{display:flex;align-items:center;gap:8px}
.preset .nav{width:44px;height:56px;border-radius:12px;background:var(--panel2);display:grid;place-items:center;font-size:22px;flex:none}
.preset .mid{flex:1;min-width:0;text-align:center;padding:2px 4px}
.preset .num{color:var(--dim);font-size:12px;letter-spacing:1px;text-transform:uppercase}
.preset .name{font-size:22px;font-weight:700;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.preset .meta{color:var(--dim);font-size:12px;margin-top:2px}
.loading .name{opacity:.45}
.snaps{display:grid;grid-template-columns:repeat(4,1fr);gap:8px}
.snaps button{background:var(--panel2);border-radius:12px;padding:12px 4px;font-size:13px;font-weight:600;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;border:2px solid transparent}
.snaps button.on{border-color:var(--acc);color:#fff;background:#173149}
h2{font-size:12px;letter-spacing:1.2px;text-transform:uppercase;color:var(--dim);margin:0 0 10px;font-weight:600}
.path{display:flex;gap:8px;overflow-x:auto;padding:2px 2px 6px;scrollbar-width:none}
.path::-webkit-scrollbar{display:none}
.path+.lbl{margin-top:8px}
.lbl{color:var(--dim);font-size:11px;margin:0 0 6px 2px}
.blk{flex:none;width:92px;height:84px;border-radius:12px;background:var(--panel2);position:relative;padding:22px 8px 8px;text-align:left;border:2px solid transparent;overflow:hidden}
.blk:before{content:"";position:absolute;left:0;top:0;right:0;height:5px;background:var(--c,#666);opacity:.35}
.blk.on:before{opacity:1}
.blk .bn{font-size:12px;font-weight:600;line-height:1.2;display:-webkit-box;-webkit-line-clamp:3;-webkit-box-orient:vertical;overflow:hidden}
.blk.off .bn{color:var(--dim)}
.blk.io{height:58px;padding-top:10px}.blk.io .pw{display:none}
.blk .pw{position:absolute;right:6px;top:9px;width:9px;height:9px;border-radius:50%;background:#444}
.blk.on .pw{background:var(--c,#6c6);box-shadow:0 0 8px var(--c,#6c6)}
.blk.sel{border-color:var(--c,#fff)}
.arrow{flex:none;align-self:center;color:#444;font-size:14px}
.ed-head{display:flex;align-items:center;gap:12px;margin-bottom:14px}
.ed-head .sw{flex:none}
.ed-head .tt{flex:1;min-width:0}
.ed-head .tt b{display:block;font-size:18px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.ed-head .tt span{color:var(--dim);font-size:12px;text-transform:capitalize}
.knobs{display:grid;grid-template-columns:repeat(auto-fill,minmax(96px,1fr));gap:14px 8px}
.khead{grid-column:1/-1;font-size:12px;font-weight:600;color:var(--dim);text-transform:uppercase;letter-spacing:.5px;margin-top:6px}
.knob{display:flex;flex-direction:column;align-items:center;gap:2px;touch-action:none;user-select:none;-webkit-user-select:none}
.knob svg{width:72px;height:72px;display:block}
.knob .kl{font-size:12px;color:var(--dim);text-align:center;max-width:100%;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.knob .kv{font-size:13px;font-weight:600;font-variant-numeric:tabular-nums}
.knob.active .kv{color:var(--acc)}
.step{display:flex;align-items:center;gap:6px;height:72px}
.step button{width:30px;height:30px;border-radius:9px;background:var(--panel2);font-size:18px}
.step .sv{min-width:34px;text-align:center;font-weight:700;font-size:16px}
.sw{width:52px;height:30px;border-radius:15px;background:#3a3e46;position:relative;transition:background .15s}
.sw:after{content:"";position:absolute;width:24px;height:24px;border-radius:50%;background:#fff;left:3px;top:3px;transition:left .15s}
.sw.on{background:var(--c,var(--ok))}.sw.on:after{left:25px}
.swwrap{height:72px;display:grid;place-items:center}
.empty{color:var(--dim);text-align:center;padding:26px 8px}
.sheet{position:fixed;inset:0;z-index:20;background:rgba(0,0,0,.5);display:none}
.sheet.open{display:block}
.sheet .box{position:absolute;left:0;right:0;bottom:0;max-height:86vh;background:var(--panel);border-radius:18px 18px 0 0;display:flex;flex-direction:column;padding-bottom:env(safe-area-inset-bottom)}
.sheet .hd{display:flex;align-items:center;gap:10px;padding:14px 14px 10px}
.sheet .hd b{flex:1;font-size:17px}
.sheet select,.sheet input[type=search],.sheet input[type=text],.sheet input[type=password]{width:100%;background:var(--panel2);border:1px solid var(--line);border-radius:10px;color:var(--text);padding:11px 12px;font:inherit}
.list{overflow-y:auto;padding:0 8px 12px}
.list button{display:flex;width:100%;gap:12px;padding:12px 8px;border-radius:10px;text-align:left;align-items:center}
.list button .n{color:var(--dim);font-variant-numeric:tabular-nums;width:30px;text-align:right;font-size:13px}
.list button.cur{background:#173149}
.hint{margin:0 14px 10px;padding:9px 12px;border-radius:10px;background:#3a2f12;color:#f5d27a;font-size:13px}
summary{cursor:pointer;padding:10px 0;font-size:13px;color:var(--dim)}
.ghead{margin:16px 0 2px;font-size:11px;font-weight:600;text-transform:uppercase;letter-spacing:.06em;color:var(--dim)}.grow select{max-width:55%}
.urow{display:flex;gap:10px;align-items:center;padding:8px 0;border-bottom:1px solid var(--line);font-size:13px}.urow span{flex:1}.urow.done span{color:var(--dim);text-decoration:line-through}
.grow{display:flex;gap:10px;align-items:center;padding:7px 0;border-bottom:1px solid var(--line);font-size:13px}.grow span{flex:1}.grow b{font-variant-numeric:tabular-nums}
.list button:active{background:var(--panel2)}
.set{overflow-y:auto;padding:0 14px 16px;display:flex;flex-direction:column;gap:14px}
.set section{background:var(--panel2);border-radius:12px;padding:12px;display:flex;flex-direction:column;gap:8px}
.set h3{margin:0;font-size:14px}
.set p{margin:0;color:var(--dim);font-size:13px}
.btn{background:var(--acc);color:#04131f;font-weight:700;border-radius:10px;padding:11px 14px;text-align:center}
.btn.sec{background:#30343c;color:var(--text)}
.chd{display:flex;align-items:center;gap:8px}.chd h2{flex:1}
.mini{background:#30343c;color:var(--text);border-radius:8px;padding:6px 10px;font-size:13px;font-weight:600}
.mini.on{background:var(--acc);color:#04131f}
.blk.add{border:2px dashed var(--line);background:none;color:var(--dim);text-align:center;font-size:28px;padding:0}
.acts{display:flex;gap:8px;margin:-4px 0 14px}.acts button{flex:1;background:#30343c;color:var(--text);border-radius:9px;padding:9px 4px;font-size:13px;font-weight:600}
.acts button:disabled{opacity:.35}
.mcat{padding:10px 8px 4px;color:var(--dim);font-size:12px;text-transform:uppercase;letter-spacing:.06em}
a{color:var(--acc)}
.banner{background:#3a2a10;border:1px solid #7a5a1c;color:#ffd99a;font-size:14px}
.banner[hidden]{display:none}
.toast{position:fixed;left:50%;bottom:24px;transform:translateX(-50%);background:#30343c;padding:10px 16px;border-radius:12px;font-size:13px;opacity:0;transition:opacity .2s;pointer-events:none;z-index:30}
.toast.show{opacity:1}
</style></head><body>
<header><span id="dot" class="dot"></span><div class="t">HX Bridge<small id="stxt">connecting…</small></div>
<button class="iconbtn" id="setBtn" aria-label="Settings"><svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.7 1.7 0 0 0 .3 1.8l.1.1a2 2 0 1 1-2.8 2.8l-.1-.1a1.7 1.7 0 0 0-1.8-.3 1.7 1.7 0 0 0-1 1.5V21a2 2 0 1 1-4 0v-.1a1.7 1.7 0 0 0-1.1-1.5 1.7 1.7 0 0 0-1.8.3l-.1.1a2 2 0 1 1-2.8-2.8l.1-.1a1.7 1.7 0 0 0 .3-1.8 1.7 1.7 0 0 0-1.5-1H3a2 2 0 1 1 0-4h.1a1.7 1.7 0 0 0 1.5-1.1 1.7 1.7 0 0 0-.3-1.8l-.1-.1a2 2 0 1 1 2.8-2.8l.1.1a1.7 1.7 0 0 0 1.8.3H9a1.7 1.7 0 0 0 1-1.5V3a2 2 0 1 1 4 0v.1a1.7 1.7 0 0 0 1 1.5 1.7 1.7 0 0 0 1.8-.3l.1-.1a2 2 0 1 1 2.8 2.8l-.1.1a1.7 1.7 0 0 0-.3 1.8V9a1.7 1.7 0 0 0 1.5 1H21a2 2 0 1 1 0 4h-.1a1.7 1.7 0 0 0-1.5 1z"/></svg></button></header>
<main>
<div class="card banner" id="banner" hidden><b>The Stomp isn't answering.</b> Unplug the USB cable at the Stomp for 5 seconds and plug it back in.</div>
<div class="card preset" id="presetCard">
<button class="nav" id="prev" aria-label="Previous preset">‹</button>
<button class="mid" id="openList"><div class="num" id="pnum">—</div><div class="name" id="pname">No Stomp</div><div class="meta" id="pmeta"></div></button>
<button class="nav" id="next" aria-label="Next preset">›</button></div>
<div class="snaps" id="snaps"></div>
<div class="card"><div class="chd"><h2>Signal chain</h2><button class="mini" id="saveBtn" hidden>Save</button><button class="mini" id="editBtn">Edit</button></div><div id="chain"></div></div>
<div class="card" id="editor"></div>
</main>
<div class="sheet" id="listSheet"><div class="box"><div class="hd"><b>Presets</b><button class="mini" id="manageBtn">Manage</button><button class="iconbtn" data-close>✕</button></div>
<div class="hint" id="pickHint" hidden></div>
<div style="padding:0 14px 10px"><input type="search" id="filter" placeholder="Search presets"></div><div class="list" id="plist"></div></div></div>
<div class="sheet" id="actSheet"><div class="box"><div class="hd"><b id="aTitle"></b><button class="iconbtn" data-close>✕</button></div>
<div class="set"><button class="btn sec" id="aRename">Rename</button><button class="btn sec" id="aCopy">Copy over another preset…</button><button class="btn sec" id="aSwap">Swap with another preset…</button></div></div></div>
<div class="sheet" id="saveSheet"><div class="box"><div class="hd"><b>Save</b><button class="iconbtn" data-close>✕</button></div>
<div class="set"><section><h3>Name</h3><input type="text" id="sName" maxlength="16" autocomplete="off"></section>
<section><h3>Save into</h3><select id="sTo"></select><p id="sNote"></p></section><button class="btn" id="sGo">Save</button></div></div></div>
<div class="sheet" id="modelSheet"><div class="box"><div class="hd"><b id="mTitle">Add block</b><button class="iconbtn" data-close>✕</button></div>
<div style="padding:0 14px 10px"><input type="search" id="mfilter" placeholder="Search models"></div><div class="list" id="mlist"></div></div></div>
<div class="sheet" id="setSheet"><div class="box"><div class="hd"><b>Settings</b><button class="iconbtn" data-close>✕</button></div>
<div class="set">
<section><h3>Connection</h3><p id="connInfo"></p><button class="btn sec" id="refresh">Re-read presets</button></section>
<section><h3>Home Wi-Fi</h3><p id="wifiInfo"></p>
<form method="post" action="/wifi" style="display:flex;flex-direction:column;gap:8px"><input type="text" name="ssid" placeholder="Wi-Fi name" autocomplete="off"><input type="password" name="pass" placeholder="Password"><button class="btn">Save and restart</button></form></section>
<section><h3>Name and access point</h3><p>The bridge answers at <i>name</i>.local. Its own Wi-Fi comes on only when it can't join the home Wi-Fi.</p>
<form method="post" action="/wifi" onsubmit="if(!this.appass.value)this.appass.disabled=true" style="display:flex;flex-direction:column;gap:8px"><label>Name (a-z, 0-9, -)<input type="text" name="host" id="netHost" pattern="[a-z0-9]([a-z0-9-]{0,30}[a-z0-9])?" required autocomplete="off"></label><label>Access point name<input type="text" name="apssid" id="netAp" maxlength="32" required autocomplete="off"></label><label>Access point password<input type="password" name="appass" minlength="8" maxlength="63" placeholder="unchanged" autocomplete="new-password"></label><button class="btn">Save and restart</button></form></section>
<section><h3>Undo history</h3><p>Every preset, IR and global change made from here or by Claude. Undo puts back what it replaced.</p><button class="btn sec" id="undoBtn">Undo the last change</button><div id="undoList"></div></section>
<section><h3>Global settings</h3><p>The Stomp's Global Settings and Global EQ. They affect every preset; each change goes in the undo history.</p><div id="globList"></div></section>
<section><h3>Impulse responses</h3><p>The IRs stored on the Stomp. An IR block picks one with IR Select. Importing a .wav resamples it to 48 kHz and keeps the first 2048 samples of its first channel. Imports and deletes go in the undo history, and the bridge checks the presets first (about 10 s).</p><div id="irList"></div>
<div style="display:flex;flex-direction:column;gap:8px;margin-top:10px"><input type="file" id="irFile" accept=".wav,audio/*"><select id="irSlot"></select><button class="btn sec" id="irBtn">Import IR</button></div></section>
<section><h3>Model names</h3><p id="catInfo"></p></section>
<section><h3>Firmware</h3><p>Upload a firmware.bin to update over Wi-Fi.</p><input type="file" id="fw" accept=".bin"><button class="btn sec" id="fwBtn">Update firmware</button><p><a href="/log" target="_blank">Device log</a></p></section>
</div></div></div>
<div class="toast" id="toast"></div>
<script>
const $=id=>document.getElementById(id);
let ws,cat=null,ctl=null,status={},presets=[],P=null,sel=null,focus=null,drag=null;
const COL={amp:'#e5484d',preamp:'#e5484d',cab:'#b5651d',cabmicirs:'#b5651d',cabmicirswithpan:'#b5651d',distortion:'#f76b15',compressor:'#ffc53d',gate:'#ffc53d',eq:'#a1a7b3',modulation:'#3e9bff',delay:'#30c26a',reverb:'#ff9f40',
'pitch-synth':'#a78bfa',filter:'#c084fc',wah:'#ec4899',volumepan:'#22c5c5',sendreturn:'#94a3b8',fixed:'#94a3b8',io:'#94a3b8'};
const CATN={cabmicirs:'cab + IR',cabmicirswithpan:'dual cab','pitch-synth':'pitch / synth',volumepan:'volume / pan',sendreturn:'send / return',compressor:'dynamics'};
function toast(t){const e=$('toast');e.textContent=t;e.classList.add('show');clearTimeout(e._t);e._t=setTimeout(()=>e.classList.remove('show'),t.length>40?4000:1800)}
function send(o){if(ws&&ws.readyState==1)ws.send(JSON.stringify(o))}
function bname(b){return model(b.m).n+(b.m2?' + '+model(b.m2).n:'')}
function model(m){const c=cat&&cat[m];return c?{n:c.n,c:c.c,np:c.np,p:c.p}:{n:'Model '+m,c:'',p:null}}
// A block saved by older firmware can have fewer plain params than the catalog (new params
// are added at the end of the plain list), so the "@" params line up by the block's own np.
function crow(b,mi,k){if(!mi.p)return null;if(b.np==null||mi.np==null)return mi.p[k]||null;
 return k<b.np?(k<mi.np?mi.p[k]:null):(mi.p[mi.np+k-b.np]||null)}
// A dual block's second model (amp+cab, cab+cab) has its values at k = 64 + i (as the bridge
// addresses them); b.v gets them merged in when the preset arrives.
function meta(b,k){const h2=k>=64,mi=model(h2?b.m2:b.m);const v=b.v[k];const r=h2?crow({np:b.np2},mi,k-64):crow(b,mi,k);const nm=r?r[0]:'#'+((h2?k-64:k)+1);if(r&&r[1]!=null){const p=r;return{n:p[0],vt:p[1],min:+p[2],max:+p[3],d:p[4]}}
 if(typeof v=='boolean')return{n:nm,vt:2,min:0,max:1,d:''};
 if(Number.isInteger(v)&&Math.abs(v)<64)return{n:nm,vt:0,min:Math.min(0,v),max:Math.max(10,v),d:''};
 const lo=v<0?Math.floor(v*2):0,hi=v>1?Math.ceil(v*2):1;return{n:nm,vt:1,min:lo,max:hi,d:''}}
// Params the catalog has no name or type for (Multi-Head's internal ones): HX Edit hides them too.
function hiddenP(b,k){const h2=k>=64,mi=model(h2?b.m2:b.m),r=h2?crow({np:b.np2},mi,k-64):crow(b,mi,k);return!!(r&&r[1]==null&&/^#\d/.test(r[0]))}
function hz(v){return v>=1000?(v/1000).toFixed(v>=10000?1:2)+' kHz':Math.round(v)+' Hz'}
// HX Edit's display specs (catalog "d", from HelixControls.json): choice names, printf formats
// per value range, scaling. Falls back to the guesses below for types without a spec.
function cf(f,x){return f.replace(/%([-+ #0]*)(\d*)(?:\.(\d+))?([dfs%])/g,(a,fl,w,pr,c)=>{if(c=='%')return'%';
 let s=c=='d'?String(Math.round(x)):c=='f'?x.toFixed(pr===undefined?6:+pr):String(x);if(/^-0(\.0*)?$/.test(s))s=s.slice(1);
 if(fl.includes('+')&&!s.startsWith('-'))s='+'+s;if(w&&s.length<+w)s=(fl.includes('0')?'0':' ').repeat(+w-s.length)+s;return s})}
function fmtSpec(sp,m,v){const F=sp.format;
 if(Array.isArray(F)&&typeof F[0]=='string'){let i=typeof v=='boolean'?+v:Math.round(v);if(F.length==m.max-m.min+1&&m.min!=0)i-=m.min;return F[i]!==undefined?F[i]:String(i)}
 let x=typeof v=='boolean'?+v:v;
 if(sp.minimumValue!=null&&sp.maximumValue!=null&&m.max>m.min)x=sp.minimumValue+(x-m.min)/(m.max-m.min)*(sp.maximumValue-sp.minimumValue);
 else x=x*(sp.dspToDisplayScale||1)+(sp.dspToDisplayIntegerOffset||0);
 if(Array.isArray(F)){const e=F.find(e=>x>=e.lowerBound&&x<e.upperBound)||F[F.length-1];return cf(e.formatUnits||e.format||'%.1f',x*(e.unitsMultiplier||1))}
 if(typeof F=='string')return cf(sp.formatUnits||F,x);
 return sp.isDiscrete?String(Math.round(x)):(Math.round(x*10)/10).toString()}
function fmt(m,v){const d=m.d||'';if(d=='ir_select'){const i=Math.round(v),r=IRS.find(x=>x.slot==i);return i+' '+(r?r.name:IRS.loaded?'(empty)':'')}const sp=ctl&&ctl[d];if(sp)try{return fmtSpec(sp,m,v)}catch(_){}
 if(m.vt==2)return v?'On':'Off';
 if(m.vt==0)return String(Math.round(v)+(d.includes('1based')?1:0));
 if(/cut$/.test(d)){if(d.includes('high')&&v>=m.max-1)return'Off';if(d.includes('low')&&v<=20)return'Off';return hz(v)}
 if(/freq|frequency/.test(d))return hz(v);
 if(d.startsWith('percent'))return Math.round(v*100)+'%';
 if(d.startsWith('volume')||(/level|gain/i.test(m.n)&&m.min<0))return(v>0?'+':'')+v.toFixed(1)+' dB';
 if(/time|attack|release|decay|hold/.test(d))return v<1?Math.round(v*1000)+' ms':v.toFixed(2)+' s';
 if(d=='pan'){const x=Math.round((v-.5)*200);return x==0?'C':x<0?'L'+(-x):'R'+x}
 if(d=='cents')return v.toFixed(0)+' c';
 if(d=='cab_mic_distance')return v.toFixed(1)+'"';
 if(d.startsWith('generic_knob')||d=='raw_knob')return(v*10).toFixed(1);
 const r=Math.abs(m.max-m.min);return v.toFixed(r<=2?2:r<=20?1:0)}
function connect(){ws=new WebSocket(`ws://${location.host}/ws`);
 ws.onmessage=e=>{let m;try{m=JSON.parse(e.data)}catch(_){return}on(m)};
 ws.onclose=()=>{status={};renderStatus();setTimeout(connect,1500)};ws.onopen=()=>renderStatus()}
function on(m){switch(m.t){
 case'result':if(!m.ok||/^(saved|renamed|copied|swapped|put back|wrote)|->/.test(m.msg))toast(m.msg);if($('setSheet').classList.contains('open')){loadUndo();if(!m.ok||/->|global|put back/.test(m.msg))loadGlobals()}break;
 case'status':status=m;renderStatus();if(m.cfg&&!IRS.loaded)loadIrs();break;
 case'irs':loadIrs();break;
 case'presets':presets=m.names||[];renderList();renderPreset();break;
 case'preset':{const same=P&&P.pos==m.pos&&P.name==m.name;P=m;(m.blocks||[]).concat(m.io||[]).forEach(b=>{if(b.v2)b.v2.forEach((x,i)=>b.v[64+i]=x)});if(!same||!blk(sel))sel=P.blocks.length?(blk(focus)||P.blocks.find(b=>b.on)||P.blocks[0]).s:null;renderAll();break}
 case'loading':if(P){P.loading=true;P.pos=m.pos;renderPreset()}break;
 case'focus':focus=m.s;if(blk(m.s)&&sel!=m.s&&!(drag&&Date.now()-drag.t<1500)){sel=m.s;renderChain();renderEditor()}break;
 case'snap':if(P){P.snap=m.n;renderSnaps()}break;
 case'tempo':if(P){P.tempo=m.v;renderPreset()}break;
 case'block':{const b=blk(m.s);if(b){b.on=m.on;renderChain();if(b.s==sel)renderEditorHead()}break}
 case'param':{const b=blk(m.s);if(!b)break;if(drag&&drag.s==m.s&&drag.k==m.k&&Date.now()-drag.t<800)break;b.v[m.k]=typeof b.v[m.k]=='boolean'?!!m.v:m.v;if(b.s==sel)updateParam(b,m.k);break}}}
function blk(s){return P&&(P.blocks.find(b=>b.s==s)||(P.io||[]).find(b=>b.s==s))}
let IRS=[];function loadIrs(){fetch('/api/irs').then(r=>r.json()).then(j=>{IRS=j.irs||[];IRS.loaded=true;renderEditor();if(typeof renderIrs=='function')renderIrs()}).catch(()=>{})}
const ION={in:'Input',out:'Output',split:'Split',join:'Merge'};
function renderAll(){renderPreset();renderSnaps();renderChain();renderEditor()}
function renderStatus(){const open=ws&&ws.readyState==1,live=status.usb&&status.editor&&status.notify;
 $('dot').className='dot'+(open&&live?' ok':open?' warn':'');
 $('stxt').textContent=!open?'offline':!status.usb?'no Stomp':live?'live':status.stuck?'Stomp not answering':'connecting to Stomp…';
 $('banner').hidden=!(open&&status.usb&&status.stuck);
 $('connInfo').textContent=!open?'Not connected to the bridge.':`USB: ${status.usb?'connected':'no Stomp'} · storage ${status.cfg?'✓':'✗'} · editor ${status.editor?'✓':'✗'} · events ${status.notify?'✓':'✗'} · up ${Math.round((status.up||0)/60)} min`;
 $('wifiInfo').textContent=(status.sta?`Connected to ${status.sta} (${status.ip}, ${status.rssi} dBm). Also reachable as ${status.host}.local.`:'Not connected to a home network.')+(status.ap?` The bridge's own Wi-Fi "${status.apssid}" is on.`:'');
 for(const [id,k] of [['netHost','host'],['netAp','apssid']]){const e=$(id);if(e&&!e.value&&document.activeElement!==e&&status[k])e.value=status[k];}
 $('catInfo').textContent=status.catalog?(cat?`Catalog loaded: ${Object.keys(cat).length} models.`:'Catalog stored on the device.'):'No catalog on the device yet: blocks show as numbers. Run tools/make_catalog.py --upload hx-bridge.local on the PC.';
 if(status.catalog&&!cat)loadCat()}
function renderPreset(){const c=$('presetCard');
 if(!P||!P.have){$('pnum').textContent=status.usb?'reading…':'—';$('pname').textContent=status.usb?'…':'No Stomp';$('pmeta').textContent='';return}
 c.classList.toggle('loading',!!P.loading);
 $('pnum').textContent='Preset '+(P.pos+1)+(presets.length?' / '+presets.length:'');
 $('pname').textContent=P.loading&&presets[P.pos]?presets[P.pos]:P.name||'(no name)';
 $('pmeta').textContent=P.tempo?Math.round(P.tempo*10)/10+' BPM':''}
function renderSnaps(){const e=$('snaps');e.innerHTML='';if(!P||!P.have)return;
 P.snaps.forEach((n,i)=>{const b=document.createElement('button');b.textContent=!n||/^snapshot ?\d+$/i.test(n)?'Snap '+(i+1):n;b.className=i==P.snap?'on':'';
  b.onclick=()=>{send({t:'snap',n:i});P.snap=i;renderSnaps()};e.appendChild(b)})}
function tile(b){const mi=model(b.m),t=document.createElement('button');t.className='blk '+(b.on?'on':'off')+(b.s==sel?' sel':'');t.style.setProperty('--c',COL[mi.c]||'#888');
 t.innerHTML='<span class="pw"></span><div class="bn"></div>';t.querySelector('.bn').textContent=b.x?ION[b.x]+(b.x=='split'||b.x=='join'?' · '+model(b.m).n.replace(/^(Split|Mixer) ?/,''):''):bname(b);if(b.x)t.classList.add('io');
 let lp;t.onpointerdown=()=>{if(!b.x)lp=setTimeout(()=>{lp=null;toggle(b)},550)};t.onpointerup=t.onpointerleave=()=>{if(lp){clearTimeout(lp);lp=0}};
 t.onclick=()=>{if(lp===null)return;sel=b.s;renderChain();renderEditor()};return t}
function renderEditChain(e){for(const[lbl,a]of[['Path A',1],['Path B',11]]){const l=document.createElement('div');l.className='lbl';l.textContent=lbl;e.appendChild(l);
  const row=document.createElement('div');row.className='path';
  for(let s=a;s<a+8;s++){const b=blk(s);if(b){row.appendChild(tile(b));continue}
   const t=document.createElement('button');t.className='blk add';t.textContent='+';t.setAttribute('aria-label','Add a block in slot '+s);const full=P.blocks.length>=8;if(full)t.style.opacity=.35;
   t.onclick=()=>full?toast('8 blocks is the most the Stomp holds. Delete one first.'):pickModel(s,false);row.appendChild(t)}
  e.appendChild(row)}}
function renderChain(){const e=$('chain');e.innerHTML='';$('editBtn').classList.toggle('on',edit);$('editBtn').textContent=edit?'Done':'Edit';$('saveBtn').hidden=!P||!P.have;
 if(!P||!P.have){e.innerHTML='<div class="empty">Waiting for the Stomp…</div>';return}
 if(edit){renderEditChain(e);const s=e.querySelector('.blk.sel');if(s)s.scrollIntoView({block:'nearest',inline:'nearest'});return}
 if(!P.blocks.length){e.innerHTML='<div class="empty">This preset has no blocks.</div>';return}
 const hasB=P.blocks.some(b=>b.b);
 for(const pb of hasB?[false,true]:[false]){const list=P.blocks.filter(b=>b.b==pb);if(!list.length)continue;
  if(hasB){const l=document.createElement('div');l.className='lbl';l.textContent=pb?'Path B':'Path A';e.appendChild(l)}
  const row=document.createElement('div');row.className='path';
  list.forEach((b,i)=>{if(i){const a=document.createElement('span');a.className='arrow';a.textContent='›';row.appendChild(a)}
   row.appendChild(tile(b))});
  e.appendChild(row)}
 if(P.io&&P.io.length){const l=document.createElement('div');l.className='lbl';l.textContent='Input, output'+(hasB?', split and merge':'');e.appendChild(l);
  const row=document.createElement('div');row.className='path';P.io.filter(b=>hasB||!/split|join/.test(b.x)).forEach(b=>row.appendChild(tile(b)));e.appendChild(row)}
 const s=e.querySelector('.blk.sel');if(s)s.scrollIntoView({block:'nearest',inline:'nearest'})}
function toggle(b){b.on=!b.on;send({t:'toggle',s:b.s,on:b.on});renderChain();if(b.s==sel)renderEditorHead();if(navigator.vibrate)navigator.vibrate(15)}
function renderEditorHead(){const b=blk(sel),h=$('edHead');if(!b||!h)return;const s=h.querySelector('.sw');s.classList.toggle('on',b.on)}
function renderEditor(){const e=$('editor');const b=blk(sel);
 if(!b){e.innerHTML='<div class="empty">'+(P&&P.have?'Tap a block to edit it.':'Parameters appear here.')+'</div>';return}
 const mi=model(b.m),col=COL[mi.c]||'#888';e.style.setProperty('--c',col);
 e.innerHTML='<div class="ed-head" id="edHead"><div class="tt"><b></b><span></span></div><button class="sw" aria-label="Block on/off"></button></div>'+(edit&&!b.x?'<div class="acts"><button data-a="l">‹ Move</button><button data-a="r">Move ›</button><button data-a="m">Replace</button><button data-a="d">Delete</button></div>':'')+'<div class="knobs" id="knobs"></div>';
 if(edit){const lo=b.s>10?11:1,hi=lo+7;e.querySelectorAll('.acts button').forEach(x=>{const a=x.dataset.a;
  if(a=='l')x.disabled=b.s<=lo;if(a=='r')x.disabled=b.s>=hi;
  x.onclick=()=>{if(a=='l'||a=='r'){const to=b.s+(a=='l'?-1:1);send({t:'move',s:b.s,to});sel=to;drag={s:-1,k:-1,t:Date.now()}}
   else if(a=='m')pickModel(b.s,true);else if(confirm('Delete '+mi.n+'?'))send({t:'del',s:b.s})}})}
 e.querySelector('.tt b').textContent=b.x?ION[b.x]:bname(b);e.querySelector('.tt span').textContent=b.x?(b.x=='split'||b.x=='join'?mi.n:'fixed'):(CATN[mi.c]||mi.c||'block')+' · slot '+b.s+(cat?'':' · model '+b.m);
 const sw=e.querySelector('.sw');sw.hidden=!!b.x;sw.classList.toggle('on',b.on);sw.onclick=()=>toggle(b);
 const ks=$('knobs');let h2=false;b.v.forEach((v,k)=>{if(hiddenP(b,k))return;if(k>=64&&!h2){h2=true;const h=document.createElement('div');h.className='khead';h.textContent=model(b.m2).n;ks.appendChild(h)}ks.appendChild(control(b,k))})}
const A0=135,A1=405;
function arc(a0,a1,r){const p=a=>[36+r*Math.cos(a*Math.PI/180),36+r*Math.sin(a*Math.PI/180)];const[s,e]=[p(a0),p(a1)];return`M${s[0].toFixed(2)} ${s[1].toFixed(2)}A${r} ${r} 0 ${a1-a0>180?1:0} 1 ${e[0].toFixed(2)} ${e[1].toFixed(2)}`}
function control(b,k){const m=meta(b,k),w=document.createElement('div');w.className='knob';w.id='k'+k;
 const lab='<div class="kl"></div>';
 if(m.vt==2){w.innerHTML='<div class="swwrap"><button class="sw"></button></div>'+lab+'<div class="kv"></div>';
  w.querySelector('button').onclick=()=>setParam(b,k,!b.v[k])}
 else if(m.vt==0&&m.max-m.min<=24){w.innerHTML='<div class="step"><button>−</button><span class="sv"></span><button>+</button></div>'+lab+'<div class="kv"></div>';
  const bs=w.querySelectorAll('button');bs[0].onclick=()=>setParam(b,k,Math.max(m.min,Math.round(b.v[k])-1));bs[1].onclick=()=>setParam(b,k,Math.min(m.max,Math.round(b.v[k])+1))}
 else{w.innerHTML='<svg viewBox="0 0 72 72"><path d="'+arc(A0,A1,28)+'" stroke="#33373f" stroke-width="6" fill="none" stroke-linecap="round"/><path class="va" stroke="var(--c)" stroke-width="6" fill="none" stroke-linecap="round"/><circle cx="36" cy="36" r="19" fill="#2b2f37"/><line class="ind" x1="36" y1="36" x2="36" y2="21" stroke="#fff" stroke-width="3" stroke-linecap="round"/></svg>'+lab+'<div class="kv"></div>';
  knobDrag(w,b,k,m);w.querySelector('.kv').onclick=()=>{const t=prompt(m.n+' ('+m.min+' … '+m.max+')',b.v[k]);if(t!==null&&t!==''&&!isNaN(+t))setParam(b,k,Math.min(m.max,Math.max(m.min,+t)))}}
 w.querySelector('.kl').textContent=m.n;fill(w,b,k,m);return w}
function fill(w,b,k,m){const v=b.v[k];w.querySelector('.kv').textContent=fmt(m,v);
 if(m.vt==2)w.querySelector('.sw').classList.toggle('on',!!v);
 else if(w.querySelector('.sv')){w.querySelector('.sv').textContent=fmt(m,v);w.querySelector('.kv').textContent=''}
 else{const f=m.max>m.min?Math.min(1,Math.max(0,(v-m.min)/(m.max-m.min))):0,a=A0+f*(A1-A0);
  w.querySelector('.va').setAttribute('d',f>0.003?arc(A0,a,28):'');const ind=w.querySelector('.ind'),r=a*Math.PI/180;
  ind.setAttribute('x2',(36+15*Math.cos(r)).toFixed(2));ind.setAttribute('y2',(36+15*Math.sin(r)).toFixed(2))}}
function updateParam(b,k){const w=$('k'+k);if(w)fill(w,b,k,meta(b,k))}
function setParam(b,k,v){b.v[k]=v;updateParam(b,k);send({t:'param',s:b.s,k,v})}
function knobDrag(w,b,k,m){const svg=w.querySelector('svg');let y0,v0,last=0,timer;
 const push=()=>{last=Date.now();send({t:'param',s:b.s,k,v:b.v[k]})};
 svg.onpointerdown=e=>{svg.setPointerCapture(e.pointerId);y0=e.clientY;v0=b.v[k];w.classList.add('active');drag={s:b.s,k,t:Date.now()}};
 svg.onpointermove=e=>{if(y0==null)return;const span=m.max-m.min;let v=v0+(y0-e.clientY)/220*span*(e.shiftKey?.2:1);v=Math.min(m.max,Math.max(m.min,v));if(m.vt==0)v=Math.round(v);
  b.v[k]=v;drag.t=Date.now();updateParam(b,k);clearTimeout(timer);if(Date.now()-last>45)push();else timer=setTimeout(push,50)};
 svg.onpointerup=svg.onpointercancel=()=>{if(y0==null)return;y0=null;w.classList.remove('active');clearTimeout(timer);push();drag.t=Date.now()}}
function renderList(){const f=$('filter').value.toLowerCase(),e=$('plist');e.innerHTML='';
 presets.forEach((n,i)=>{if(f&&!n.toLowerCase().includes(f))return;const b=document.createElement('button');b.className=P&&P.pos==i?'cur':'';
  b.innerHTML='<span class="n">'+(i+1)+'</span><span></span>';b.lastChild.textContent=n||'(empty)';
  b.onclick=()=>pickPreset(i);e.appendChild(b)})}
// Stored presets: Manage -> tap a preset -> rename / copy over / swap. Every write sends the
// name this page shows for the target ("expect"); the bridge refuses if the slot holds
// something else, and keeps what it replaces in the undo history.
let manage=false,pmode=null,actPos=-1;const Q=s=>'“'+s+'”';
function renderPick(){const h=$('pickHint');$('manageBtn').classList.toggle('on',manage||!!pmode);
 if(pmode){h.hidden=false;h.textContent=(pmode.act=='copy'?'Copy ':'Swap ')+(pmode.from+1)+' '+Q(presets[pmode.from])+(pmode.act=='copy'?' over which preset?':' with which preset?')}
 else if(manage){h.hidden=false;h.textContent='Tap a preset to rename, copy or swap it.'}else h.hidden=true}
function pickPreset(i){
 if(pmode){const a=pmode;pmode=null;manage=false;renderPick();if(i==a.from)return;
  if(a.act=='copy'){if(confirm('Copy '+(a.from+1)+' '+Q(presets[a.from])+' over '+(i+1)+' '+Q(presets[i])+'?\n\n'+Q(presets[i])+' is replaced. You can undo this in Settings.'))send({t:'pcopy',pos:a.from,to:i,expect:presets[i]})}
  else if(confirm('Swap '+(a.from+1)+' '+Q(presets[a.from])+' and '+(i+1)+' '+Q(presets[i])+'?'))send({t:'pswap',pos:a.from,to:i,expect:presets[a.from],name:presets[i]});
  closeSheets();return}
 if(manage){$('aTitle').textContent=(i+1)+' '+presets[i];actPos=i;$('actSheet').classList.add('open');return}
 select(i);closeSheets()}
$('manageBtn').onclick=()=>{if(pmode)pmode=null;else manage=!manage;renderPick()};
$('aRename').onclick=()=>{const i=actPos,o=presets[i];const n=prompt('New name for '+(i+1)+' '+Q(o)+' (up to 16 characters)',o);closeSheets();manage=false;renderPick();
 if(n&&n.trim()&&n.trim()!=o)send({t:'prename',pos:i,name:n.trim().slice(0,16),expect:o})};
$('aCopy').onclick=()=>{pmode={act:'copy',from:actPos};$('actSheet').classList.remove('open');renderPick();renderList()};
$('aSwap').onclick=()=>{pmode={act:'swap',from:actPos};$('actSheet').classList.remove('open');renderPick();renderList()};
function openSave(){if(!P||!P.have)return;$('sName').value=P.name||'';const s=$('sTo');s.innerHTML='';
 presets.forEach((n,i)=>{const o=document.createElement('option');o.value=i;o.textContent=(i+1)+'  '+n+(i==P.pos?'  (loaded)':'');s.appendChild(o)});s.value=P.pos;noteSave();$('saveSheet').classList.add('open')}
function noteSave(){const i=+$('sTo').value;$('sNote').textContent='Replaces '+(i+1)+' '+Q(presets[i])+'. You can undo this in Settings.'}
$('sTo').onchange=noteSave;
$('sGo').onclick=()=>{const i=+$('sTo').value,n=$('sName').value.trim().slice(0,16)||presets[i];
 if(i!=P.pos&&!confirm('Save into '+(i+1)+' '+Q(presets[i])+'? That preset is replaced.'))return;send({t:'psave',pos:i,name:n,expect:presets[i]});closeSheets()};
function loadUndo(){fetch('/api/undo').then(r=>r.json()).then(j=>{const e=$('undoList');e.innerHTML='';const l=j.list||[];
 if(!l.length){e.innerHTML='<p>Nothing yet.</p>';return}
 l.slice(0,15).forEach(u=>{const r=document.createElement('div');r.className='urow'+(u.undone?' done':'');const t=document.createElement('span');
  t.textContent='#'+u.seq+'  '+(u.kind=='preset'?'Preset '+(u.pos+1)+' '+Q(u.name):u.kind=='ir'?'IR '+u.slot+' '+(u.name?Q(u.name):'(empty)'):'Global '+(gname(u.id)||u.id)+' was '+glabel(u.id,u.old))+' — '+u.what;r.appendChild(t);
  if(!u.undone){const b=document.createElement('button');b.className='mini';b.textContent='Put back';b.onclick=()=>{if(confirm('Put back what #'+u.seq+' replaced?'))send({t:'undo',seq:u.seq})};r.appendChild(b)}
  e.appendChild(r)})}).catch(()=>{})}
$('undoBtn').onclick=()=>{if(confirm('Undo the last change?'))send({t:'undo',seq:0})};
function loadGlobals(){const e=$('globList');e.innerHTML='<p>Reading…</p>';fetch('/api/globals').then(r=>r.json()).then(j=>{e.innerHTML='';
 let grp='';(j.globals||[]).forEach(g=>{if(g.group!=grp){grp=g.group;const h=document.createElement('h4');h.className='ghead';h.textContent=grp;e.appendChild(h)}
  const r=document.createElement('div');r.className='grow';const t=document.createElement('span');t.textContent=g.name;
  if(g.choices){const s=document.createElement('select');g.choices.forEach((c,k)=>{const o=document.createElement('option');o.value=k;o.textContent=c;s.appendChild(o)});
   const cur=g.value==null?-1:g.type=='bool'?(g.value?1:0):g.value-g.min;s.value=cur;if(g.value==null)s.disabled=true;
   s.onchange=()=>{const k=+s.value;if(!confirm(g.name+': '+g.choices[cur]+' → '+g.choices[k]+'?')){s.value=cur;return}send({t:'gset',id:g.id,v:g.type=='bool'?k==1:g.min+k})};
   r.append(t,s);e.appendChild(r);return}
  const v=document.createElement('b');const off=/Cut$/.test(g.name)&&(g.value<=19.95||g.value>=20050);v.textContent=g.value==null?'?':off?'Off':(+g.value.toFixed(2))+(g.unit?' '+g.unit:'');
  const b=document.createElement('button');b.className='mini';b.textContent='Change';
  b.onclick=()=>{const n=prompt(g.name+' ('+g.min+' to '+g.max+(g.unit?' '+g.unit:'')+')',g.value);if(n==null||n.trim()=='')return;const x=parseFloat(n);
   if(isNaN(x)||x<g.min||x>g.max)return toast('Use a number from '+g.min+' to '+g.max);send({t:'gset',id:g.id,v:x})};
  r.append(t,v,b);e.appendChild(r)});
 GN={};GD={};(j.globals||[]).concat(j.settings||[]).forEach(g=>GN[g.id]=g.name);(j.globals||[]).forEach(g=>GD[g.id]=g);
 if(j.settings&&j.settings.length){const d=document.createElement('details');const sm=document.createElement('summary');sm.textContent='All device settings ('+j.settings.length+', read-only)';d.appendChild(sm);
  j.settings.forEach(g=>{const r=document.createElement('div');r.className='urow';const t=document.createElement('span');t.textContent=g.name.replace(/([a-z0-9])([A-Z])/g,'$1 $2').replace(/([A-Z]+)([A-Z][a-z])/g,'$1 $2');const v=document.createElement('b');
   v.textContent=typeof g.value=='boolean'?(g.value?'On':'Off'):typeof g.value=='number'&&!Number.isInteger(g.value)?+g.value.toFixed(3):g.value;r.title='id '+g.id;r.append(t,v);d.appendChild(r)});e.appendChild(d)}
 else if(j.note){const p=document.createElement('p');p.textContent=j.note;e.appendChild(p)}
 loadUndo()}).catch(()=>{e.innerHTML='<p>Could not read them.</p>'})}
let GN={},GD={};function gname(id){return GN[id]}
function glabel(id,v){const g=GD[id];if(!g||!g.choices)return v;const k=g.type=='bool'?(v?1:0):v-g.min;return g.choices[k]!=null?g.choices[k]:v}
function renderIrs(){const e=$('irList'),s=$('irSlot');if(!e)return;e.innerHTML='';
 if(!IRS.loaded){e.innerHTML='<p>Reading…</p>';return}if(!IRS.length)e.innerHTML='<p>No IRs stored.</p>';
 IRS.forEach(x=>{const r=document.createElement('div');r.className='urow';const t=document.createElement('span');t.style.flex='1';t.textContent=x.slot+'  '+x.name;
  const b=document.createElement('button');b.className='mini';b.textContent='Delete';b.onclick=()=>irDelete(x);r.append(t,b);e.appendChild(r)});
 const keep=s.value;s.innerHTML='';let first=0;for(let i=1;i<=128;i++){const r=IRS.find(x=>x.slot==i);if(!r&&!first)first=i;const o=document.createElement('option');o.value=i;o.textContent='Into slot '+i+(r?' (replaces '+r.name+')':' (empty)');s.appendChild(o)}
 s.value=keep&&!IRS.find(x=>x.slot==+keep)?keep:String(first||1)}
// POST to the bridge; offers to go ahead anyway when presets use the IR (force=1).
async function irPost(url,body,what){toast(what+'…');for(const force of[0,1]){const r=await fetch(url+(force?'&force=1':''),{method:'POST',headers:{'Content-Type':'application/octet-stream'},body});const t=(await r.text()).trim();
  if(r.ok){toast(t);loadIrs();return true}if(!force&&/use IR/.test(t)&&confirm(t.replace(/ \(force to go ahead\)/,'')+'. Those presets would lose this IR. Go ahead anyway?'))continue;toast(t);return false}}
function irDelete(x){if(confirm('Delete IR '+x.slot+' '+Q(x.name)+'? You can undo this in Settings.'))irPost('/api/irs/delete?slot='+x.slot+'&expect='+encodeURIComponent(x.name),'','Checking the presets')}
$('irBtn').onclick=async()=>{const f=$('irFile').files[0];if(!f)return toast('Pick a .wav file first');const slot=+$('irSlot').value,cur=IRS.find(x=>x.slot==slot);
 let name=prompt('Name for the IR',f.name.replace(/\.[^.]+$/,'').replace(/[^\x20-\x7e]/g,'').slice(0,63));if(name==null)return;name=name.replace(/[^\x20-\x7e]/g,'').trim().slice(0,63);if(!name)return toast('The IR needs a name');
 if(cur&&!confirm('Replace IR '+slot+' '+Q(cur.name)+'? You can undo this in Settings.'))return;
 let smp;try{const ctx=new OfflineAudioContext(1,2048,48000);const buf=await ctx.decodeAudioData(await f.arrayBuffer());smp=new Float32Array(2048);smp.set(buf.getChannelData(0).subarray(0,2048))}catch(_){return toast('Could not read that file as audio')}
 irPost('/api/irs?slot='+slot+'&name='+encodeURIComponent(name)+'&expect='+encodeURIComponent(cur?cur.name:''),smp.buffer,cur?'Checking the presets':'Importing')};
function select(i){if(!presets.length&&!P)return;const n=presets.length||128;i=(i+n)%n;send({t:'select',pos:i});if(P){P.loading=true;P.pos=i;renderPreset()}}
function loadCat(){if(loadCat.busy)return;loadCat.busy=1;fetch('/catalog.json').then(r=>r.ok?r.json():null).then(j=>{if(j&&j.m){cat=j.m;ctl=j.d||null;renderAll();renderStatus()}}).catch(()=>{}).finally(()=>loadCat.busy=0)}
const NOADD={io:1,fixed:1,cabmicirswithpan:1};let pick=null;
function pickModel(s,replace){if(!cat)return toast('The model list is not on the bridge yet');pick={s,replace};$('mTitle').textContent=replace?'Replace slot '+s:'Add a block in slot '+s;
 $('mfilter').value='';renderModels();$('modelSheet').classList.add('open');$('mlist').scrollTop=0}
function renderModels(){const f=$('mfilter').value.toLowerCase(),e=$('mlist');e.innerHTML='';const by={};
 for(const id in cat){const m=cat[id];if(NOADD[m.c])continue;const nm=m.n+(m.s?' (stereo)':'');if(f&&!(nm.toLowerCase().includes(f)||(CATN[m.c]||m.c).toLowerCase().includes(f)))continue;(by[m.c]=by[m.c]||[]).push([nm,+id])}
 let n=0;for(const c of Object.keys(by).sort((a,b)=>(CATN[a]||a).localeCompare(CATN[b]||b))){const h=document.createElement('div');h.className='mcat';h.textContent=CATN[c]||c;e.appendChild(h);
  by[c].sort((a,b)=>a[0].localeCompare(b[0])).forEach(([nm,id])=>{if(++n>400)return;const b=document.createElement('button');b.innerHTML='<span></span>';b.firstChild.textContent=nm;
   b.onclick=()=>{send(pick.replace?{t:'model',s:pick.s,m:id}:{t:'add',s:pick.s,m:id});sel=pick.s;closeSheets()};e.appendChild(b)})}
 if(!n)e.innerHTML='<div class="empty">No models match.</div>'}
let edit=false;
$('editBtn').onclick=()=>{edit=!edit;renderChain();renderEditor()};
$('saveBtn').onclick=openSave;
$('mfilter').oninput=renderModels;
function closeSheets(){document.querySelectorAll('.sheet').forEach(s=>s.classList.remove('open'))}
$('openList').onclick=()=>{manage=false;pmode=null;renderPick();renderList();$('listSheet').classList.add('open');const c=$('plist').querySelector('.cur');if(c)c.scrollIntoView({block:'center'})};
$('prev').onclick=()=>P&&select(P.pos-1);$('next').onclick=()=>P&&select(P.pos+1);
$('setBtn').onclick=()=>{renderStatus();$('setSheet').classList.add('open');loadUndo();loadGlobals();loadIrs()};
$('filter').oninput=renderList;$('refresh').onclick=()=>{send({t:'refresh'});toast('Re-reading…')};
document.querySelectorAll('.sheet').forEach(s=>s.onclick=e=>{if(e.target==s||e.target.hasAttribute('data-close'))closeSheets()});
$('fwBtn').onclick=async()=>{const f=$('fw').files[0];if(!f)return toast('Choose a .bin file first');const fd=new FormData();fd.append('firmware',f);toast('Uploading…');
 try{const r=await fetch('/update',{method:'POST',body:fd});toast(r.ok?'Updated, restarting…':'Update failed')}catch(e){toast('Upload failed')}};
renderAll();loadCat();connect();
</script></body></html>)HTML";
