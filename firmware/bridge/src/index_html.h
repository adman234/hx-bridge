#pragma once
// The phone page. Model and parameter names come from /catalog.json (uploaded from the PC);
// without it the page still works with numbered models and parameters.
static const char INDEX_HTML[] = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="theme-color" content="#0d0e11">
<title>HX Bridge</title>
<style>
:root{--bg:#0d0e11;--s1:#16181d;--s2:#1f2229;--s3:#2a2e37;--ln:#2b2f38;--tx:#eceef2;--dm:#9aa0ab;--ac:#4fb3ff;--ab:#15304a;--bad:#ff5d5d;--df:#ffd166;--e:cubic-bezier(.2,.8,.2,1);color-scheme:dark}
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
[hidden]{display:none!important}
html,body{margin:0;background:var(--bg);color:var(--tx);font:15px/1.35 system-ui,-apple-system,Segoe UI,Roboto,sans-serif}
body{padding:0 0 calc(16px + env(safe-area-inset-bottom));overflow-x:hidden}
button{font:inherit;color:inherit;background:none;border:0;padding:0;cursor:pointer}
input,select{font:inherit;font-size:16px}
:focus-visible{outline:2px solid var(--ac);outline-offset:2px}
a{color:var(--ac)}
header,.preset,.ptabs button,.slot,.nm small,.ios,.ph,.sheet .hd,.knob,.cw,.list button,.menu button,.urow,.grow,.cnote,.cnote label{display:flex;align-items:center}
header{position:sticky;top:0;z-index:5;background:#0d0e11e6;backdrop-filter:blur(12px);-webkit-backdrop-filter:blur(12px);padding:calc(6px + env(safe-area-inset-top)) 10px 6px 14px;gap:8px;border-bottom:1px solid var(--ln)}
.dot{width:10px;height:10px;border-radius:50%;background:var(--bad);flex:none;box-shadow:0 0 8px currentColor}
.dot.ok{background:#3ecf6e}.dot.warn{background:#f5b942}
header .t{font-weight:650;flex:1;min-width:0}
header small{font-weight:400;margin-left:6px;font-size:13px}
header .t,.name,.snaps button,.nm b,.ph b,.sheet .hd b,.kl,.menu small,.cgrid>*,.wd .sv{white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.ib,.nav{width:44px;height:44px;border-radius:12px;display:grid;place-items:center;background:var(--s2);flex:none}
.ib:active,.nav:active,.list button:active,.menu button:active{background:var(--s3)}
.pill{height:36px;padding:0 14px;border-radius:18px;background:var(--s3);font-weight:600;font-size:14px;flex:none;transition:.2s}
.pill.on,.mini.on,.btn{background:var(--ac);color:#04131f}
.pill.disc{background:none;color:#ff8a8a;padding:0 10px}
.cp{display:flex;gap:8px}.cp input{flex:1;min-width:0;font:13px ui-monospace,Consolas,monospace}
.mrow{display:flex;align-items:center;justify-content:space-between;gap:12px;font-weight:600}
main,.col,.nm,#panel,.box,.set,.set section,.fm,.set label,.menu{display:flex;flex-direction:column}
main{padding:10px;max-width:760px;margin:0 auto;gap:8px;transition:margin .25s var(--e)}
.card{background:var(--s1);border-radius:16px;padding:10px}
.banner{background:#3a2a10;border:1px solid #7a5a1c;color:#ffd99a;font-size:14px}
.preset{gap:6px;padding:6px}
.nav{height:52px}
.mid{flex:1;min-width:0;padding:2px 4px}
.num{display:block;font-size:12px}
.name{display:block;font-size:20px;font-weight:700;transition:opacity .2s}
.loading .name{opacity:.45}
.snaprow{display:flex;gap:6px}
.snaps{flex:1;min-width:0;display:grid;grid-auto-flow:column;grid-auto-columns:minmax(0,1fr);gap:4px;background:var(--s1);border-radius:14px;padding:4px}
.snaps:empty{display:none}
.snaps button{height:40px;border-radius:10px;font-size:13px;font-weight:600;padding:0 3px}
.snaps .on{background:var(--ab);color:#fff;box-shadow:inset 0 0 0 2px var(--ac)}
.snaprow .ib{height:48px;width:48px;border-radius:14px;background:var(--s1);color:var(--ac)}
.chain{padding:8px}
.ptabs{display:flex;gap:4px;background:var(--bg);border-radius:12px;padding:3px;margin-bottom:8px}
.ptabs button{flex:1;height:40px;border-radius:9px;font-weight:600;font-size:14px;justify-content:center;gap:6px}
.ptabs .on{background:var(--s3);color:var(--tx)}
.ptabs .drop,.slot.swap{box-shadow:inset 0 0 0 2px var(--ac)}
.ptabs b{font-size:11px;min-width:18px;line-height:18px;border-radius:9px;background:var(--ln);padding:0 5px}
.ptabs b:empty{display:none}
.paths{display:grid;gap:8px}
.col{gap:6px;min-width:0}
.lbl{display:none;color:var(--dm);font-size:11px;margin-left:4px;text-transform:uppercase;letter-spacing:.08em;font-weight:600}
@media(max-width:719px){.paths:not(.vb) .b,.vb .a{display:none}}
.slot{position:relative;height:52px;border-radius:12px;min-width:0;transition:.15s}
.slot,.del,.knob{user-select:none;-webkit-user-select:none;-webkit-touch-callout:none}
.full{background:var(--s2);padding-left:4px}
.full:before{content:"";position:absolute;left:0;top:9px;bottom:9px;width:4px;border-radius:0 3px 3px 0;background:var(--c);opacity:.3}
.slot.on:before{opacity:1;box-shadow:0 0 10px var(--c)}
.slot.sel{background:var(--s3);box-shadow:inset 0 0 0 2px var(--c)}
.handle{width:38px;height:100%;display:grid;place-items:center;touch-action:none;cursor:grab;flex:none}
.nm{flex:1;min-width:0;height:100%;text-align:left;justify-content:center;gap:2px;padding:0 4px}
.nm b{font-size:15px;font-weight:600}
.off .nm b,.mcat,.ch,.ios button,.add,.handle,.ptabs button,.snaps button,.nav,.num,header small,.nm small,.kl,.khead,.pnote,.set p,.set label,.menu button,.cnote,.ios span,.msg,.n,.rl,.poff,summary,.ghead{color:var(--dm)}
.nm small{gap:3px;font-size:12px;white-space:nowrap}
.nm span{overflow:hidden;text-overflow:ellipsis;margin-right:5px}
.nm i{width:8px;height:8px;border-radius:2px;border:1.5px solid var(--c);flex:none}
.nm i.on{background:var(--c)}
.nm .cur{outline:1.5px solid #fff;outline-offset:1px}
.nm em,.snapc .kl:before{font-style:normal;font-size:10px;font-weight:800;color:#04131f;background:var(--ac);border-radius:3px;padding:0 3px;margin-left:4px;line-height:13px}
.sw{width:52px;height:30px;border-radius:15px;background:#3a3e46;position:relative;transition:.18s;flex:none}
.sw:after{content:"";position:absolute;width:24px;height:24px;border-radius:50%;background:#fff;left:3px;top:3px;transition:transform .18s var(--e)}
.sw.on{background:var(--c,#3ecf6e)}.sw.on:after{transform:translateX(22px)}
.sm{width:40px;height:24px;margin:0 4px}
.sm:before{content:"";position:absolute;inset:-14px -4px}
.sm:after{width:18px;height:18px}.sm.on:after{transform:translateX(16px)}
.del{width:44px;height:100%;position:relative;flex:none;touch-action:none}
.del svg{position:absolute;left:8px;top:calc(50% - 14px);width:28px;height:28px;pointer-events:none}
.del .bg{fill:#ff5d5d22;transition:fill .2s}
.ring{fill:none;stroke:var(--bad);stroke-width:2.6;stroke-dasharray:75.4;stroke-dashoffset:75.4;transform:rotate(-90deg);transform-origin:14px 14px}
.arm .ring{stroke-dashoffset:0;transition:stroke-dashoffset .6s linear}
.arm .bg{fill:#ff5d5d55}
.del .x{stroke:var(--bad);stroke-width:2.4;stroke-linecap:round;fill:none}
.empty{height:44px;border:1.5px dashed var(--ln)}
.add{width:100%;height:100%;display:grid;place-items:center}
.dim{opacity:.35}.lift{opacity:.25}
.slot.drop{border:1.5px solid var(--ac);background:var(--ab)}
.drop .add{color:var(--ac)}
.ghost{position:fixed;z-index:40;pointer-events:none;box-shadow:0 16px 36px #000a;margin:0;will-change:transform;transform:scale(1.03)}
.land{transition:transform .15s ease-out}
.ios{gap:6px;margin-top:8px;flex-wrap:wrap}
.ios span{font-size:12px;margin:0 2px 0 4px}
.ios button{background:var(--s2);border-radius:10px;height:36px;padding:0 12px;font-size:13px}
.ios .sel{box-shadow:inset 0 0 0 2px #94a3b8;color:var(--tx)}
.msg{text-align:center;padding:22px 8px}
#panel{position:fixed;left:0;right:0;bottom:0;margin:0 auto;max-width:760px;z-index:15;background:var(--s1);border-radius:20px 20px 0 0;box-shadow:0 -12px 40px #0009;max-height:58vh;transform:translateY(105%);visibility:hidden;transition:transform .25s var(--e),visibility 0s .25s;padding-bottom:env(safe-area-inset-bottom);overflow:hidden}
#panel:before{content:"";position:absolute;top:0;left:0;right:0;height:3px;background:var(--c)}
#panel.open{transform:none;visibility:visible;transition:transform .25s var(--e)}
.ph,.sheet .hd{gap:8px;padding:10px 8px 8px 14px}
.ph{border-bottom:1px solid var(--ln)}
.ph div{flex:1;min-width:0}
.ph b,.sheet .hd b{display:block;flex:1;min-width:0;font-size:17px}
.ph span{color:var(--dm);font-size:12px}
.pb{overflow-y:auto;padding:12px 10px 16px}
.pb,.list,.set,.cwrap{overscroll-behavior:contain}
.pnote{font-size:12px;margin:-2px 2px 12px}
.pnote button{color:var(--ac);font-size:12px;text-decoration:underline;padding:4px 0}
.knobs{display:grid;grid-template-columns:repeat(auto-fill,minmax(80px,1fr));gap:14px 6px}
.khead,.mcat,.ghead,.lbl{font-size:12px;font-weight:600;text-transform:uppercase;letter-spacing:.06em}
.khead{grid-column:1/-1;margin-top:6px}
.knob{position:relative;flex-direction:column;gap:2px;touch-action:none}
.knob svg{width:60px;height:60px;border-radius:50%;cursor:ns-resize}
.tr,.va{stroke:#33373f;stroke-width:6;fill:none;stroke-linecap:round}
.va{stroke:var(--c)}
.knob circle{fill:#2b2f37}
.ind{stroke:#fff;stroke-width:3;stroke-linecap:round}
.kl{font-size:12px;max-width:100%}
.snapc .kl:before{content:"S";margin:0 3px 0 0;font-size:9px;vertical-align:1px}
.kv{font-size:13px;font-weight:600;min-height:18px;padding:0 4px}
.active .kv{color:var(--ac)}
.rst{position:absolute;top:-4px;right:0;width:28px;height:28px;border-radius:50%;background:var(--s3);display:grid;place-items:center}
.rst:before{content:"";position:absolute;inset:-6px}
.cw{height:60px;gap:4px}
.step button{width:36px;height:36px;border-radius:10px;background:var(--s3);font-size:18px}
.sv{min-width:30px;text-align:center;font-weight:700}
.wd{grid-column:span 2}.wd .sv{flex:1;min-width:0}.wd .step{width:100%;padding:0 4px}
.sheet{position:fixed;inset:0;z-index:20;background:#0008;visibility:hidden;opacity:0;transition:opacity .2s,visibility 0s .22s}
.sheet.open{visibility:visible;opacity:1;transition:opacity .2s}
.box{position:absolute;left:0;right:0;bottom:0;max-width:760px;margin:0 auto;max-height:88vh;background:var(--s1);border-radius:20px 20px 0 0;padding-bottom:env(safe-area-inset-bottom);transform:translateY(40px);transition:transform .25s var(--e)}
.open .box{transform:none}
.sheet input:not([type=checkbox]):not([type=file]),.sheet select{width:100%;background:var(--s2);border:1px solid var(--ln);border-radius:12px;color:var(--tx);padding:11px 12px;min-height:46px}
.srch{padding:0 14px 10px}
.list{overflow-y:auto;padding:0 8px 12px}
.list button{width:100%;gap:12px;min-height:48px;padding:10px 8px;border-radius:10px;text-align:left}
.n{width:30px;text-align:right;font-size:13px;flex:none}
.list .cur{background:var(--ab)}
.mcat{position:sticky;top:0;z-index:1;background:var(--s1);padding:10px 8px 6px}
.hint{margin:0 14px 10px;padding:9px 12px;border-radius:10px;background:#3a2f12;color:#f5d27a;font-size:13px}
.set{overflow-y:auto;padding:0 14px 16px;gap:12px}
.set section,.fm,.set label,.menu{gap:10px}
.set label{gap:4px;font-size:13px}
.set p{margin:0;font-size:13px}
.menu{gap:6px}
.menu button{gap:10px;min-height:56px;padding:8px 8px 8px 14px;border-radius:12px;background:var(--s2);text-align:left}
.menu span{flex:1;min-width:0}
.menu b{display:block;color:var(--tx);font-weight:600}
.menu small{display:block;font-size:12px}
.btn{font-weight:700;border-radius:12px;min-height:46px;padding:11px 14px}
.sec,.mini{background:var(--s3);color:var(--tx)}
.mini{border-radius:10px;min-height:36px;padding:6px 12px;font-size:13px;font-weight:600;flex:none}
summary{cursor:pointer;padding:12px 0;font-size:13px}
.ghead{margin:14px 0 0;font-size:11px}
.urow,.grow{gap:10px;min-height:48px;padding:6px 0;border-bottom:1px solid var(--ln);font-size:13px}
.urow span,.grow span{flex:1;min-width:0}
.done span{color:var(--dm);text-decoration:line-through}
.urow small{display:inline-block;margin-left:6px;padding:0 6px;border-radius:6px;background:var(--s3);color:var(--dm);font-size:11px}
.grow select{max-width:55%;min-height:40px;padding:6px 8px}
.cnote{font-size:12px;padding:0 14px 8px;flex-wrap:wrap;gap:6px 12px}
.cnote label{gap:8px;color:var(--tx);min-height:36px}
.cnote input{width:20px;height:20px;accent-color:var(--ac);margin:0}
.cwrap{overflow:hidden auto;padding:0 10px 16px}
.cgrid{display:grid;font-size:12px}
.cgrid>*{padding:8px 3px;border-bottom:1px solid var(--ln);min-width:0;text-align:center}
.num,.sv,.kv,.cgrid,.grow b{font-variant-numeric:tabular-nums}
.rl{text-align:left;padding-left:6px}
.ch{position:sticky;top:0;z-index:1;background:var(--s1);font-weight:700;padding:6px 2px;border-bottom:2px solid var(--ln);font-size:11px;line-height:1.25}
.ch small{display:block;font-size:10px}
button.ch.cur{color:var(--ac);border-bottom-color:var(--ac)}
.bh{grid-column:1/-1;text-align:left;font-weight:700;font-size:13px;border-left:4px solid var(--c);padding:8px 10px;margin-top:10px;background:var(--s2);border-radius:8px;border-bottom:0}
.v{background:linear-gradient(var(--dm),var(--dm)) no-repeat 3px calc(100% - 3px)/calc(var(--f) - 6px) 2px}
.v.df{background-image:linear-gradient(var(--df),var(--df))}
.cgrid .cur{box-shadow:inset 0 0 0 99px #4fb3ff14}
.df{color:var(--df);font-weight:700}
.toast{position:fixed;left:50%;bottom:calc(24px + env(safe-area-inset-bottom));transform:translate(-50%,10px);background:#30343c;padding:10px 16px;border-radius:12px;font-size:13px;opacity:0;transition:.2s;pointer-events:none;z-index:50;max-width:90vw;text-align:center;box-shadow:0 8px 24px #0008}
.toast.show{opacity:1;transform:translate(-50%,0)}
@media(min-width:720px){.ptabs{display:none}.paths{grid-template-columns:1fr 1fr}.lbl{display:block}}
@media(min-width:1100px){#panel{left:auto;right:16px;top:72px;bottom:16px;width:440px;max-height:none;border-radius:18px;transform:translateX(calc(100% + 24px))}.po main{margin-left:max(16px,calc(50vw - 616px));max-width:min(760px,calc(100vw - 504px))}}
@media(prefers-reduced-motion:reduce){*,:before,:after{transition-duration:0s!important}}
</style></head><body>
<header><span id="dot" class="dot"></span><div class="t">HX Bridge<small id="stxt">connecting…</small></div>
<button class="pill disc" id="discBtn" hidden>Discard</button><button class="pill" id="saveBtn" hidden>Save</button><button class="ib" id="setBtn" data-i="set" aria-label="Settings"></button></header>
<main>
<div class="card banner" id="banner" hidden><b>The Stomp isn't answering.</b> Unplug the USB cable at the Stomp for 5 seconds and plug it back in.</div>
<div class="card banner" id="pcBanner" hidden><b id="pcbT"></b> <span id="pcbD"></span> <button class="btn sec" id="pcbBtn"></button></div>
<div class="card preset" id="presetCard">
<button class="nav" id="prev" data-i="left" aria-label="Previous preset"></button>
<button class="mid" id="openList" aria-label="Choose a preset"><span class="num" id="pnum">-</span><span class="name" id="pname">No Stomp</span></button>
<button class="nav" id="next" data-i="right" aria-label="Next preset"></button></div>
<div class="snaprow"><div class="snaps" id="snaps" role="group" aria-label="Snapshots"></div><button class="ib" id="cmpBtn" data-i="cmp" aria-label="Compare snapshots" hidden></button></div>
<div class="card chain"><div class="ptabs" id="ptabs" role="tablist" hidden><button data-p="0" role="tab">Path A<b></b></button><button data-p="1" role="tab">Path B<b></b></button></div><div id="chain"></div></div>
</main>
<div id="panel" role="region" aria-labelledby="ptitle" aria-hidden="true"><div class="ph"><div><b id="ptitle"></b><span id="psub"></span></div><button class="mini" id="pmodel">Change</button><button class="sw" id="psw" aria-label="Block on/off"></button><button class="ib" id="pclose" data-i="x" aria-label="Close settings"></button></div><div class="pb" id="pbody"></div></div>
<div class="sheet" id="listSheet" aria-label="Presets"><div class="box"><div class="hd"><b>Presets</b><button class="mini" id="manageBtn">Manage</button><button data-close></button></div>
<div class="hint" id="pickHint" hidden></div>
<div class="srch"><input type="search" id="filter" placeholder="Search presets" aria-label="Search presets"></div><div class="list" id="plist"></div></div></div>
<div class="sheet" id="actSheet" aria-labelledby="aTitle"><div class="box"><div class="hd"><b id="aTitle"></b><button data-close></button></div>
<div class="set"><button class="btn sec" id="aRename">Rename</button><button class="btn sec" id="aCopy">Copy over another preset…</button><button class="btn sec" id="aSwap">Swap with another preset…</button></div></div></div>
<div class="sheet" id="saveSheet" aria-label="Save"><div class="box"><div class="hd"><b>Save</b><button data-close></button></div>
<div class="set"><label>Name<input type="text" id="sName" maxlength="16" autocomplete="off"></label>
<label>Save into<select id="sTo"></select></label><p id="sNote"></p><button class="btn" id="sGo">Save</button></div></div></div>
<div class="sheet" id="modelSheet" aria-labelledby="mTitle"><div class="box"><div class="hd"><b id="mTitle">Add block</b><button data-close></button></div>
<div class="srch"><input type="search" id="mfilter" placeholder="Search models" aria-label="Search models"></div><div class="list" id="mlist"></div></div></div>
<div class="sheet" id="cmpSheet" aria-label="Compare snapshots"><div class="box"><div class="hd"><b>Compare snapshots</b><button data-close></button></div>
<div class="cnote"><span>Yellow = different from the snapshot you're on. Tap a snapshot to switch to it, or a block to edit it.</span><label><input type="checkbox" id="cmpAll"> Show everything</label></div>
<div class="cwrap" id="cmpBody"></div></div></div>
<div class="sheet" id="setSheet" aria-labelledby="setTitle"><div class="box"><div class="hd"><button class="ib" id="setBack" data-i="left" aria-label="Back to settings" hidden></button><b id="setTitle">Settings</b><button data-close></button></div>
<div class="set" id="setBody"><nav class="menu" id="setMenu"></nav>
<section data-t="Connection"><p id="connInfo"></p><button class="btn sec" id="refresh">Re-read presets</button></section>
<section data-t="Home Wi-Fi" data-p="esp32"><p id="wifiInfo"></p>
<form method="post" action="/wifi" class="fm"><input type="text" name="ssid" placeholder="Wi-Fi name" aria-label="Wi-Fi name" autocomplete="off"><input type="password" name="pass" placeholder="Password" aria-label="Wi-Fi password"><button class="btn">Save and restart</button></form></section>
<section data-t="Name and access point" data-p="esp32"><p>The bridge answers at <i>name</i>.local. Its own Wi-Fi comes on only when it can't join the home Wi-Fi.</p>
<form method="post" action="/wifi" onsubmit="if(!this.appass.value)this.appass.disabled=true" class="fm"><label>Name (a-z, 0-9, -)<input type="text" name="host" id="netHost" pattern="[a-z0-9]([a-z0-9-]{0,30}[a-z0-9])?" required autocomplete="off"></label><label>Access point name<input type="text" name="apssid" id="netAp" maxlength="32" required autocomplete="off"></label><label>Access point password<input type="password" name="appass" minlength="8" maxlength="63" placeholder="unchanged" autocomplete="new-password"></label><button class="btn">Save and restart</button></form></section>
<section data-t="History" data-d="Undo a change" data-f="g"><p>Every preset, IR and global setting change made from here or by Claude. Undo puts back what that change replaced.</p><button class="btn sec" id="undoBtn">Undo the last change</button><div id="undoList"></div></section>
<section data-t="Global settings" data-d="Global Settings and Global EQ" data-f="g"><p>The Stomp's Global Settings and Global EQ. They affect every preset; each change goes in the history.</p><div id="globList"></div></section>
<section data-t="Impulse responses" data-f="i"><p>The IRs stored on the Stomp. An IR block picks one with IR Select. Importing a .wav resamples it to 48 kHz and keeps the first 2048 samples of its first channel. Imports and deletes go in the history, and the bridge checks the presets first (about 10 s).</p><div id="irList"></div>
<div class="fm"><input type="file" id="irFile" accept=".wav,audio/*" aria-label="IR file"><select id="irSlot" aria-label="IR slot"></select><button class="btn sec" id="irBtn">Import IR</button></div></section>
<section data-t="Model names"><p id="catInfo"></p></section>
<section data-t="Claude (MCP)"><p>Lets Claude, or another MCP client, read and change the Stomp through this bridge.</p><div class="mrow"><span id="mcpState">MCP</span><button class="sw" id="mcpSw" aria-label="MCP on/off"></button></div><label>Address<span class="cp"><input type="text" id="mcpUrl" readonly aria-label="MCP address"><button class="btn sec" data-copy="mcpUrl">Copy</button></span></label><label>Add it to Claude Code (run on the computer)<span class="cp"><input type="text" id="mcpCmd" readonly aria-label="Claude Code command"><button class="btn sec" data-copy="mcpCmd">Copy</button></span></label><p id="mcpInfo"></p></section>
<section data-t="Firmware" data-d="Update over Wi-Fi, device log" data-p="esp32"><p>Upload a firmware.bin to update over Wi-Fi.</p><input type="file" id="fw" accept=".bin" aria-label="Firmware file"><button class="btn sec" id="fwBtn">Update firmware</button><p><a href="/log" target="_blank">Device log</a></p></section>
<section data-t="This PC" data-d="USB, HX Edit, LAN access" data-p="win"><p id="pcInfo"></p><button class="btn sec" id="pcRel"></button>
<div class="mrow"><span>Hand the Stomp to HX Edit when it starts</span><button class="sw" id="pcAuto" aria-label="Hand the Stomp to HX Edit when it starts"></button></div>
<div class="mrow"><span>Keep running and start with Windows</span><button class="sw" id="pcStart" aria-label="Keep running and start with Windows"></button></div>
<div class="mrow"><span>LAN access (phone, other computers)</span><button class="sw" id="pcLan" aria-label="LAN access"></button></div>
<p>With LAN access on, other devices need the link below once (it carries a token; MCP clients send it as Authorization: Bearer). Windows may ask whether to let HX Bridge through the firewall: allow it on private networks.</p>
<div id="pcLanBox" hidden><label>Link for other devices<span class="cp"><input type="text" id="pcLanUrl" readonly aria-label="LAN link"><button class="btn sec" data-copy="pcLanUrl">Copy</button></span></label><button class="btn sec" id="pcNewTok">Make a new link</button></div>
<p><a href="/log" target="_blank">Log</a></p></section>
</div></div></div>
<div class="toast" id="toast" role="status" aria-live="polite"></div>
<script>
const $=id=>document.getElementById(id);
const E=(t,c,x)=>{const e=document.createElement(t);if(c)e.className=c;if(x!=null)e.textContent=x;return e};
const T=(i,t)=>$(i).textContent=t,qa=s=>document.querySelectorAll(s),now=()=>Date.now(),ap=(e,v)=>e.setAttribute('aria-pressed',v),K=(e,c,f)=>e.classList.toggle(c,!!f),al=(e,t)=>e.setAttribute('aria-label',t),vib=n=>navigator.vibrate&&navigator.vibrate(n),op=id=>$(id).classList.add('open'),rc=()=>isOpen('cmpSheet')&&renderCmp();
let ws,cat=null,ctl=null,status={},presets=[],P=null,sel=null,kd=null,dirty=false,vb=false;
const COL={amp:'#e5484d',preamp:'#e5484d',cab:'#b5651d',cabmicirs:'#b5651d',cabmicirswithpan:'#b5651d',distortion:'#f76b15',compressor:'#ffc53d',gate:'#ffc53d',eq:'#a1a7b3',modulation:'#3e9bff',delay:'#30c26a',reverb:'#ff9f40',
'pitch-synth':'#a78bfa',filter:'#c084fc',wah:'#ec4899',volumepan:'#22c5c5',sendreturn:'#94a3b8',fixed:'#94a3b8',io:'#94a3b8'};
const CATN={cabmicirs:'cab + IR',cabmicirswithpan:'dual cab','pitch-synth':'pitch / synth',volumepan:'volume / pan',sendreturn:'send / return',compressor:'dynamics'};
const sv=(d,w)=>`<svg width="${w||20}" height="${w||20}" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">${d}</svg>`;
const IC={grip:sv('<path d="M5 8h14M5 12h14M5 16h14"/>',18),plus:sv('<path d="M12 5v14M5 12h14"/>',18),x:sv('<path d="M6 6l12 12M18 6L6 18"/>'),
 left:sv('<path d="M15 5l-7 7 7 7"/>'),right:sv('<path d="M9 5l7 7-7 7"/>',18),reset:sv('<path d="M3 12a9 9 0 1 0 3-6.7M3 4v5h5"/>',15),
 cmp:sv('<rect x="3" y="4" width="18" height="16" rx="2"/><path d="M9 4v16M15 4v16M3 10h18"/>'),
 set:sv('<path d="M4 7h9M17 7h3M4 17h3M11 17h9"/><circle cx="15" cy="7" r="2"/><circle cx="9" cy="17" r="2"/>'),
 del:'<svg viewBox="0 0 28 28" aria-hidden="true"><circle class="bg" cx="14" cy="14" r="12"/><circle class="ring" cx="14" cy="14" r="12"/><path class="x" d="M10 10l8 8M18 10l-8 8"/></svg>'};
qa('[data-i]').forEach(e=>e.innerHTML=IC[e.dataset.i]);
qa('[data-close]').forEach(b=>{b.className='ib';b.innerHTML=IC.x;al(b,'Close')});
function toast(t){const e=$('toast');e.textContent=t;K(e,'show',1);clearTimeout(e._t);e._t=setTimeout(()=>K(e,'show',0),t.length>40?4000:1800)}
function send(o){if(ws&&ws.readyState==1)ws.send(JSON.stringify(o))}
function bname(b){return model(b.m).n+(b.m2?' + '+model(b.m2).n:'')}
function model(m){const c=cat&&cat[m];return c?{n:c.n,c:c.c,np:c.np,p:c.p}:{n:'Model '+m,c:'',p:null}}
)HTML"
// A block saved by older firmware can have fewer plain params than the catalog (new params
// are added at the end of the plain list), so the "@" params line up by the block's own np.
R"HTML(function crow(b,mi,k){if(!mi.p)return null;if(b.np==null||mi.np==null)return mi.p[k]||null;
 return k<b.np?(k<mi.np?mi.p[k]:null):(mi.p[mi.np+k-b.np]||null)}
)HTML"
// A dual block's second model (amp+cab, cab+cab) has its values at k = 64 + i (as the bridge
// addresses them); b.v gets them merged in when the preset arrives. Catalog rows are
// [name, value type, min, max, display type, default].
R"HTML(function meta(b,k){const h2=k>=64,mi=model(h2?b.m2:b.m);const v=b.v[k];const r=h2?crow({np:b.np2},mi,k-64):crow(b,mi,k);const nm=r?r[0]:'#'+((h2?k-64:k)+1);if(r&&r[1]!=null){const p=r;return{n:p[0],vt:p[1],min:+p[2],max:+p[3],d:p[4],df:p[5]}}
 if(typeof v=='boolean')return{n:nm,vt:2,min:0,max:1,d:''};
 if(Number.isInteger(v)&&Math.abs(v)<64)return{n:nm,vt:0,min:Math.min(0,v),max:Math.max(10,v),d:''};
 const lo=v<0?Math.floor(v*2):0,hi=v>1?Math.ceil(v*2):1;return{n:nm,vt:1,min:lo,max:hi,d:''}}
)HTML"
// Params the catalog has no name or type for (Multi-Head's internal ones): HX Edit hides them too.
R"HTML(function hiddenP(b,k){const h2=k>=64,mi=model(h2?b.m2:b.m),r=h2?crow({np:b.np2},mi,k-64):crow(b,mi,k);return!!(r&&r[1]==null&&/^#\d/.test(r[0]))}
function near(a,b,m){const span=m?Math.abs(m.max-m.min):1;return Math.abs(+a-+b)<=Math.max(1e-4,span*.002)}
function isDef(m,v){return m.df==null||(m.vt==2||typeof v=='boolean'?!!v==!!m.df:near(v,m.df,m))}
function hz(v){return v>=1000?(v/1000).toFixed(v>=10000?1:2)+' kHz':Math.round(v)+' Hz'}
)HTML"
// HX Edit's display specs (catalog "d", from HelixControls.json): choice names, printf formats
// per value range, scaling. Falls back to the guesses below for types without a spec.
R"HTML(function cf(f,x){return f.replace(/%([-+ #0]*)(\d*)(?:\.(\d+))?([dfs%])/g,(a,fl,w,pr,c)=>{if(c=='%')return'%';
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
const isOpen=id=>$(id).classList.contains('open');
function on(m){switch(m.t){
 case'result':if(!m.ok||/^(saved|renamed|copied|swapped|put back|wrote)|->/.test(m.msg))toast(m.msg);if(m.ok&&/^saved/.test(m.msg)){dirty=false;renderSaveBtn()}if(isOpen('setSheet')){if(!m.ok||/->|global|put back/.test(m.msg))loadGlobals();else loadUndo()}break;
 case'status':status=m;renderStatus();if(m.cfg&&!IRS.loaded)loadIrs();break;
 case'irs':loadIrs();break;
 case'presets':presets=m.names||[];renderList();renderPreset();break;
 case'preset':{const same=P&&P.pos==m.pos,bl=m.blocks||[];P=m;bl.concat(m.io||[]).forEach(b=>{if(b.v2)b.v2.forEach((x,i)=>b.v[64+i]=x)});
  if(!same){dirty=false;vb=!bl.some(b=>b.s<9)&&bl.some(b=>b.s>10);if(sel!=null)closePanel(true)}else if(sel!=null&&!blk(sel))closePanel(true);
  renderAll();rc();break}
 case'loading':if(P){P.loading=true;P.pos=m.pos;renderPreset()}break;
 case'focus':if(sel!=null&&blk(m.s)&&sel!=m.s&&!(kd&&now()-kd.t<1500)){sel=m.s;renderChain();renderEditor()}break;
 case'snap':if(P){P.snap=m.n;renderSnaps();renderChain();rc()}break;
 case'tempo':if(P){P.tempo=m.v;renderPreset()}break;
 case'block':{const b=blk(m.s);if(b){b.on=m.on;scOn(m.s,m.on);renderChain();if(b.s==sel)renderEditorHead();rc()}break}
 case'param':{const b=blk(m.s);if(!b)break;if(kd&&kd.s==m.s&&kd.k==m.k&&now()-kd.t<800)break;b.v[m.k]=typeof b.v[m.k]=='boolean'?!!m.v:m.v;scVal(m.s,m.k,m.v);if(b.s==sel)updateParam(b,m.k);if(scCtl(m.s,m.k))rc();break}}}
function blk(s){return P&&(P.blocks.find(b=>b.s==s)||(P.io||[]).find(b=>b.s==s))}
)HTML"
// Snapshots: P.sc = {on: [bits by slot, per snapshot], c: [[slot, k, [value per snapshot]]]}.
R"HTML(function scCtl(s,k){return P&&P.sc&&P.sc.c.find(c=>c[0]==s&&c[1]==k)}
function scOn(s,on){if(P&&P.sc&&P.snap!=null){const m=P.sc.on;m[P.snap]=on?(m[P.snap]|(1<<s))>>>0:(m[P.snap]&~(1<<s))>>>0}}
function scVal(s,k,v){const c=scCtl(s,k);if(c)c[2][P.snap]=+v}
function snapInfo(b){if(!P||!P.sc)return null;const on=P.sc.on.map(m=>!!((m>>>b.s)&1)),ps=P.sc.c.filter(c=>c[0]==b.s);
 return{on,varies:on.some(x=>x!=on[0]),ps,pv:ps.some(c=>c[2].some(v=>!near(v,c[2][0],meta(b,c[1]))))}}
function snapName(n,i){return!n||/^snapshot ?\d+$/i.test(n)?'Snap '+(i+1):n}
let IRS=[];function loadIrs(){fetch('/api/irs').then(r=>r.json()).then(j=>{IRS=j.irs||[];IRS.loaded=true;renderEditor();renderIrs()}).catch(()=>{})}
const ION={in:'Input',out:'Output',split:'Split',join:'Merge'};
function renderAll(){renderPreset();renderSnaps();renderChain();renderEditor()}
)HTML"
// Settings: a menu of pages, each with a one-line summary; History and Global settings read
// the globals (their names label the history), Impulse responses the IR list.
R"HTML(const SECS=[...qa('#setBody>section')],MENU=$('setMenu');
SECS.forEach((s,i)=>{const b=E('button');b.innerHTML='<span><b></b><small></small></span>'+IC.right;b.querySelector('b').textContent=s.dataset.t;b.querySelector('small').textContent=s.dataset.d||'';b.onclick=()=>setPage(i);MENU.append(b)});
function setPage(i){const s=SECS[i];MENU.hidden=!!s;SECS.forEach(x=>x.hidden=x!==s);$('setBack').hidden=!s;T('setTitle',s?s.dataset.t:'Settings');$('setBody').scrollTop=0;
 if(s){if(s.dataset.f=='g')loadGlobals();else if(s.dataset.f=='i')loadIrs()}}
function sum(i,t){MENU.children[i].querySelector('small').textContent=t}
function renderStatus(){const open=ws&&ws.readyState==1,live=status.usb&&status.editor&&status.notify;
 $('dot').className='dot'+(open&&live?' ok':open?' warn':'');
 const st=!open?'offline':!status.usb?(status.released?'handed to HX Edit':status.busy?(status.hxedit?'HX Edit has the Stomp':'Stomp in use elsewhere'):'no Stomp'):live?'live':status.stuck?'Stomp not answering':'connecting to Stomp…';T('stxt',st);
 $('banner').hidden=!(open&&status.usb&&status.stuck);
 T('connInfo',!open?'Not connected to the bridge.':`USB: ${status.usb?'connected':'no Stomp'} · storage ${status.cfg?'✓':'✗'} · editor ${status.editor?'✓':'✗'} · events ${status.notify?'✓':'✗'} · up ${Math.round((status.up||0)/60)} min`);
 T('wifiInfo',(status.sta?`Connected to ${status.sta} (${status.ip}, ${status.rssi} dBm). Also reachable as ${status.host}.local.`:'Not connected to a home network.')+(status.ap?` The bridge's own Wi-Fi "${status.apssid}" is on.`:''));
 for(const [id,k] of [['netHost','host'],['netAp','apssid']]){const e=$(id);if(e&&!e.value&&document.activeElement!==e&&status[k])e.value=status[k];}
 T('catInfo',status.catalog?(cat?`Catalog loaded: ${Object.keys(cat).length} models.`:'Catalog stored on the device.'):'No catalog yet: blocks show as numbers. '+(status.plat=='win'?'Install HX Edit on this PC: the names come from it.':'Run tools/make_catalog.py --upload hx-bridge.local on the PC.'));
 sum(0,open?st+' · up '+Math.round((status.up||0)/60)+' min':st);sum(1,status.sta?status.sta+' · '+status.rssi+' dBm':'Not connected');sum(2,status.host?status.host+'.local':'');
 sum(6,cat?Object.keys(cat).length+' models':status.catalog?'Stored on the device':'Not on the device yet');
 const mon=status.mcp!==false,mh=status.host?status.host+'.local':location.host,mu='http://'+mh+'/mcp';K($('mcpSw'),'on',mon);ap($('mcpSw'),mon);T('mcpState',mon?'MCP is on':'MCP is off');
 $('mcpUrl').value=mu;$('mcpCmd').value='claude mcp add --transport http --scope user hx-bridge '+mu;
 const win=status.plat=='win',here=/^(127\.|localhost$|\[::1\]$)/.test(location.hostname);
 if(win&&!here&&status.token)$('mcpCmd').value+=' --header "Authorization: Bearer '+status.token+'"';
 if(win&&here&&status.exe)$('mcpCmd').value=`claude mcp add --scope user hx-bridge "--" "${status.exe}" --stdio`;
 if(win)T('mcpInfo',!mon?'Claude gets "MCP is turned off" until you turn it back on.':status.lan?'Programs on this PC use it as is; other computers need the token (Authorization: Bearer, as in the command above when this page is opened on one).':'Add to Claude in the HX Bridge window does this for you. Only programs on this PC can use it (LAN access is off).');
 else T('mcpInfo',(status.ip?`If ${mh} doesn't resolve on a device, use http://${status.ip}/mcp. `:'')+(mon?'There is no password: anyone on this Wi-Fi can use it while it is on.':'Claude gets "MCP is turned off" until you turn it back on.'));
 sum(7,mon?'On · '+mh+'/mcp':'Off');
 renderPc();if(status.catalog&&!cat)loadCat()}
// Windows build: the Stomp on the PC's USB is shared with HX Edit (one program at a time), LAN access.
const PCI=SECS.findIndex(s=>s.dataset.p=='win');
function renderPc(){const w=status.plat=='win',hx=status.hxedit,b=$('pcbBtn');
 SECS.forEach((s,i)=>MENU.children[i].hidden=!!s.dataset.p&&s.dataset.p!==(status.plat||'esp32'));
 let t='',d='',a='';
 if(w&&status.released){t='The Stomp is handed to HX Edit.';d=status.autorel&&hx?'The bridge takes it back when HX Edit quits.':'The bridge leaves it alone until you take it back.';a='take'}
 else if(w&&status.busy){t=hx?'HX Edit has the Stomp.':'Another program has the Stomp.';d='The bridge takes it back as soon as it is let go.'}
 else if(w&&status.usb&&hx){t='HX Edit is open, but the bridge has the Stomp.';d='Only one of them can use it at a time.';a='release'}
 $('pcBanner').hidden=!t||!(ws&&ws.readyState==1);T('pcbT',t);T('pcbD',d);b.hidden=!a;b.textContent=a=='take'?'Take it back':'Release for HX Edit';b.dataset.a=a;
 if(!w)return;
 const sw=(id,v)=>{K($(id),'on',v);ap($(id),!!v)};sw('pcAuto',status.autorel);sw('pcStart',status.autostart);sw('pcLan',status.lan);
 $('pcRel').hidden=!status.usb&&!status.released;$('pcRel').textContent=status.released?'Take the Stomp back':'Release the Stomp for HX Edit';$('pcRel').dataset.a=status.released?'take':'release';
 T('pcInfo',`The Stomp ${status.usb?'is connected to':status.present?'is plugged into':'is not plugged into'} this PC's USB. The bridge answers at http://127.0.0.1:${status.port}/${status.lan?` and, from other devices, at ${status.ip}:${status.port}`:' (this PC only)'}. Its settings and undo history are in ${status.data}.`);
 $('pcLanBox').hidden=!status.lan;$('pcLanUrl').value=status.lanurl||'';
 sum(PCI,(status.usb?'Stomp connected':status.released?'Handed to HX Edit':status.busy?'HX Edit has the Stomp':'No Stomp')+(status.lan?' · LAN on':''))}
function pcPost(o){fetch('/api/pc',{method:'POST',body:new URLSearchParams(o)}).then(r=>r.text().then(t=>toast(r.ok?t.trim().split('\n')[0]:'Could not change that'))).catch(()=>toast('Could not reach the bridge'))}
function usbAct(a){fetch('/api/usb',{method:'POST',body:new URLSearchParams({action:a})}).then(r=>r.text()).then(t=>toast(t.trim())).catch(()=>toast('Could not reach the bridge'))}
function renderPreset(){const c=$('presetCard');
 if(!P||!P.have){T('pnum',status.usb?'reading…':'-');T('pname',status.usb?'…':'No Stomp');return}
 K(c,'loading',!!P.loading);
 T('pnum','Preset '+(P.pos+1)+(presets.length?' / '+presets.length:'')+(P.tempo?' · '+Math.round(P.tempo*10)/10+' BPM':''));
 T('pname',P.loading&&presets[P.pos]?presets[P.pos]:P.name||'(no name)')}
)HTML"
// The snapshot buttons stay; only their text and state change. Long names get a smaller font.
R"HTML(function renderSnaps(){const e=$('snaps'),n=P&&P.have?P.snaps:[];
 while(e.children.length>n.length)e.lastChild.remove();
 while(e.children.length<n.length){const i=e.children.length,b=E('button');b.onclick=()=>selSnap(i);e.append(b)}
 n.forEach((s,i)=>{const b=e.children[i],t=snapName(s,i);if(b.textContent!=t){b.textContent=t;b.style.fontSize=t.length>7?Math.max(9,96/t.length)+'px':''}K(b,'on',i==P.snap);ap(b,i==P.snap)})}
function selSnap(i){send({t:'snap',n:i});P.snap=i;renderSnaps();renderChain();rc()}
function renderSaveBtn(){const b=$('saveBtn');b.hidden=$('cmpBtn').hidden=!P||!P.have;K(b,'on',dirty);b.textContent=dirty?'Save changes':'Save';$('discBtn').hidden=b.hidden||!dirty}
function edited(){if(!dirty){dirty=true;renderSaveBtn()}}
)HTML"
// The chain: path A and path B, all eight slots of each (one path at a time on a phone, with
// tabs; side by side on a wider screen). The 16 slot elements are made once and patched in
// place. Filled slots have a drag handle, a snapshot strip, an on/off switch and a
// hold-to-remove button; tapping one opens its settings in the panel (tap again to close).
// Empty slots add a block. One set of handlers on the chain serves every slot.
R"HTML(const chain=$('chain'),slots={};
(()=>{const g=E('div','paths');g.id='paths';
 for(const[p,a]of[[0,1],[1,11]]){const c=E('div','col '+(p?'b':'a'));c.append(E('div','lbl','Path '+(p?'B':'A')));
  for(let s=a;s<a+8;s++){const d=E('div','slot');d.dataset.s=s;slots[s]=d;c.append(d)}g.append(c)}
 const w=E('div','msg','Waiting for the Stomp…');w.id='wait';const io=E('div','ios');io.id='ios';chain.append(w,g,io)})();
function tabsOn(){K($('paths'),'vb',vb);[...$('ptabs').children].forEach((t,i)=>{const o=i==+vb;K(t,'on',o);t.setAttribute('aria-selected',o)})}
function renderChain(){if(dg){dg.pend=1;return}renderSaveBtn();const have=!!(P&&P.have);
 $('wait').hidden=have;$('paths').hidden=$('ios').hidden=$('ptabs').hidden=!have;if(!have)return;
 const full=P.blocks.length>=8,n=[0,0];
 for(const s in slots){const b=P.blocks.find(x=>x.s==s);if(b)n[s>10?1:0]++;fillSlot(slots[s],b,+s,full)}
 tabsOn();[...$('ptabs').children].forEach((t,i)=>t.lastChild.textContent=n[i]||'');
 const hasB=P.blocks.some(b=>b.b),io=(P.io||[]).filter(b=>hasB||!/split|join/.test(b.x)),r=$('ios'),k=io.map(b=>b.s+b.x+(b.s==sel)).join();
 if(r._k!==k){r._k=k;r.innerHTML='';if(io.length){r.append(E('span',0,'Fixed'));io.forEach(b=>{const x=E('button',b.s==sel?'sel':'',ION[b.x]);x.onclick=()=>openBlock(b.s);r.append(x)})}}}
function fillSlot(d,b,s,full){
 if(!b){if(d._m!==0){if(hold&&hold.s==s)endHold();d._m=0;d.className='slot empty';d.innerHTML='<button class="add">'+IC.plus+'</button>';al(d.firstChild,'Add a block in path '+(s>10?'B':'A')+' slot '+(s>10?s-10:s))}
  K(d,'dim',full);return}
 if(d._m!==1){d._m=1;d._k='';d.innerHTML='<span class="handle" aria-hidden="true">'+IC.grip+'</span><button class="nm"><b></b><small></small></button><button class="sw sm"></button><button class="del">'+IC.del+'</button>'}
 const mi=model(b.m),nm=bname(b),si=snapInfo(b),[,n,sw,del]=d.children;
 d.className='slot full '+(b.on?'on':'off')+(b.s==sel?' sel':'');d.style.setProperty('--c',COL[mi.c]||'#888');
 const sd=si&&(si.varies||si.pv)?si.on.map((o,i)=>'<i class="'+(o?'on':'')+(i==P.snap?' cur':'')+'"></i>').join('')+(si.pv?'<em>S</em>':''):'',k=nm+'|'+mi.c+'|'+sd;
 if(d._k!==k){d._k=k;n.firstChild.textContent=nm;const sm=n.lastChild;sm.innerHTML='<span></span>'+sd;sm.firstChild.textContent=CATN[mi.c]||mi.c||'block '+b.m;
  sm.title=sd?'On or off in snapshots 1-4'+(si.pv?'; S = settings that change per snapshot':''):'';al(sw,nm+' on/off');al(del,'Hold to remove '+nm)}
 K(sw,'on',b.on);ap(sw,b.on);n.setAttribute('aria-expanded',b.s==sel)}
chain.onclick=e=>{const d=e.target.closest('.slot');if(!d)return;const s=+d.dataset.s;
 if(e.target.closest('.add'))return P.blocks.length>=8?toast('8 blocks is the most the Stomp holds. Remove one first.'):pickModel(s,false);
 const b=blk(s);if(!b||e.target.closest('.del,.handle'))return;if(e.target.closest('.sw'))return toggle(b);openBlock(s)};
chain.oncontextmenu=e=>{if(e.target.closest('.slot'))e.preventDefault()};
chain.onpointerdown=e=>{const t=e.target.closest('.handle,.del');if(!t)return;const b=blk(+t.closest('.slot').dataset.s);if(!b)return;
 if(t.classList.contains('del'))startHold(e,t,b);else startDrag(e,t,b)};
$('ptabs').onclick=e=>{const t=e.target.closest('button');if(t){vb=t.dataset.p=='1';tabsOn()}};
)HTML"
// Remove: hold the red ✕ for 0.6 s (the ring fills); a tap only explains. Slots are patched in
// place, so a redraw keeps the hold going unless the slot empties; the timer looks the block up
// again by slot and model before it removes anything.
R"HTML(let hold=null;
function endHold(hint){if(!hold)return;const h=hold;hold=null;clearTimeout(h.t);K(h.btn,'arm',0);if(hint)toast('Hold the ✕ to remove '+h.nm)}
function startHold(e,btn,b){e.preventDefault();endHold();try{btn.setPointerCapture(e.pointerId)}catch(_){}K(btn,'arm',1);
 const h=hold={btn,s:b.s,m:b.m,nm:bname(b),x0:e.clientX,y0:e.clientY,t:setTimeout(()=>{if(hold!==h)return;hold=null;K(btn,'arm',0);const c=blk(h.s);if(c&&c.m==h.m&&btn.isConnected)removeBlock(c)},600)};
 btn.onpointermove=ev=>{if(hold===h&&Math.hypot(ev.clientX-h.x0,ev.clientY-h.y0)>24)endHold()};
 btn.onpointerup=()=>{if(hold===h)endHold(true)};btn.onpointercancel=()=>{if(hold===h)endHold()}}
function removeBlock(b){vib(30);if(sel==b.s)closePanel(true);P.blocks=P.blocks.filter(x=>x!==b);renderChain();send({t:'del',s:b.s});edited();
 toast('Removed '+bname(b)+'. Save keeps it that way.')}
)HTML"
// Drag a block by its handle onto another slot, in either path: an empty slot moves it there,
// a filled one swaps the two. Hovering a path tab switches to that path. Slot positions are
// measured once (and again after a tab switch), so each frame only moves the ghost.
R"HTML(let dg=null;
function measure(){const y=scrollY,R=el=>{const r=el.getBoundingClientRect();return[el,r.left,r.top+y,r.right,r.bottom+y]};
 dg.rs=Object.values(slots).filter(el=>el!==dg.el&&el.offsetParent).map(R);dg.ts=[...$('ptabs').children].filter(t=>t.offsetParent).map(R)}
function hit(a,x,y){for(const q of a)if(x>=q[1]&&x<q[3]&&y>=q[2]&&y<q[4])return q[0];return null}
function startDrag(e,h,b){e.preventDefault();const el=slots[b.s];try{h.setPointerCapture(e.pointerId)}catch(_){}
 const r=el.getBoundingClientRect(),g=el.cloneNode(true);K(g,'ghost',1);K(g,'sel',0);
 Object.assign(g.style,{left:r.left+'px',top:r.top+'px',width:r.width+'px',height:r.height+'px'});document.body.append(g);
 K(el,'lift',1);vib(10);
 dg={b,el,g,r,x0:e.clientX,y0:e.clientY,x:e.clientX,y:e.clientY,tgt:null,tab:null,raf:0,bot:innerHeight-(isOpen('panel')&&innerWidth<1100?$('panel').offsetHeight:0)};measure();
 const loop=()=>{if(!dg)return;const{x,y}=dg,py=y+scrollY;g.style.transform=`translate3d(${x-dg.x0}px,${y-dg.y0}px,0) scale(1.03)`;
  const tab=hit(dg.ts,x,py);if(tab!==dg.tab){if(dg.tab)K(dg.tab,'drop',0);if(tab)K(tab,'drop',1);dg.tab=tab;dg.tt=now()}
  if(tab&&!tab.classList.contains('on')&&now()-dg.tt>250){vb=tab.dataset.p=='1';tabsOn();measure();vib(5)}
  const t=y<dg.bot?hit(dg.rs,x,py):null;
  if(t!==dg.tgt){if(dg.tgt)dg.tgt.classList.remove('drop','swap');if(t){K(t,t._m?'swap':'drop',1);vib(5)}dg.tgt=t}
  if(y<90)scrollBy(0,-9);else if(y>dg.bot-50)scrollBy(0,9);
  dg.raf=requestAnimationFrame(loop)};
 dg.raf=requestAnimationFrame(loop);
 const mv=ev=>{if(dg){dg.x=ev.clientX;dg.y=ev.clientY}},up=()=>{removeEventListener('pointermove',mv);removeEventListener('pointerup',up);removeEventListener('pointercancel',up);if(!dg)return;
  const d=dg;dg=null;cancelAnimationFrame(d.raf);if(d.tab)K(d.tab,'drop',0);K(g,'land',1);
  if(d.tgt){const to=+d.tgt.dataset.s,tr=d.tgt.getBoundingClientRect();d.tgt.classList.remove('drop','swap');g.style.transform=`translate3d(${tr.left-d.r.left}px,${tr.top-d.r.top}px,0)`;setTimeout(()=>{g.remove();K(d.el,'lift',0);moveBlock(d.b,to)},150)}
  else{g.style.transform='none';setTimeout(()=>{g.remove();K(d.el,'lift',0);if(d.pend)renderChain()},150)}};
 addEventListener('pointermove',mv);addEventListener('pointerup',up);addEventListener('pointercancel',up)}
function moveBlock(b,to){const from=b.s,o=P.blocks.find(x=>x.s==to);if(o){o.s=from;o.b=from>10}b.s=to;b.b=to>10;
 if(sel==from)sel=to;else if(o&&sel==to)sel=from;kd={s:-1,k:-1,t:now()};renderChain();if(sel!=null)renderEditor();send({t:'move',s:from,to});edited();
 if(slots[to].animate)slots[to].animate([{boxShadow:'inset 0 0 0 2px var(--ac)'},{}],{duration:600})}
function toggle(b){b.on=!b.on;scOn(b.s,b.on);send({t:'toggle',s:b.s,on:b.on});renderChain();if(b.s==sel)renderEditorHead();vib(15);edited()}
)HTML"
// The settings panel slides up from the bottom (docked at the right on a wide screen); the page
// keeps room for it so the chain stays reachable.
R"HTML(const wide=()=>innerWidth>=1100;
function openBlock(s){if(sel===s&&isOpen('panel')){closePanel();return}sel=s;if(s>0&&s<9||s>10&&s<19)vb=s>10;renderChain();renderEditor();openPanel()}
function openPanel(){const p=$('panel');K(p,'open',1);p.setAttribute('aria-hidden','false');K(document.body,'po',1);requestAnimationFrame(()=>{fitPanel();if(wide())return;
 const el=document.querySelector('.slot.sel,.ios .sel');if(el){const r=el.getBoundingClientRect(),bot=innerHeight-p.offsetHeight;
  if(r.bottom>bot-8)scrollBy({top:r.bottom-bot+16,behavior:'smooth'});else if(r.top<64)scrollBy({top:r.top-72,behavior:'smooth'})}})}
function fitPanel(){document.body.style.paddingBottom=isOpen('panel')&&!wide()?$('panel').offsetHeight+16+'px':''}
function closePanel(quiet){sel=null;const p=$('panel');K(p,'open',0);p.setAttribute('aria-hidden','true');K(document.body,'po',0);document.body.style.paddingBottom='';if(!quiet)renderChain()}
function renderEditorHead(){const b=blk(sel);if(b){K($('psw'),'on',b.on);ap($('psw'),b.on)}}
)HTML"
// The controls are rebuilt only when the block, its model or its snapshot settings change;
// otherwise the values are filled into the controls already there.
R"HTML(function renderEditor(){const b=blk(sel);if(!b){if(isOpen('panel'))closePanel(true);return}
 const mi=model(b.m),e=$('pbody');$('panel').style.setProperty('--c',COL[mi.c]||'#888');
 T('ptitle',b.x?ION[b.x]:bname(b));
 T('psub',b.x?(b.x=='split'||b.x=='join'?mi.n:'fixed block'):(CATN[mi.c]||mi.c||'block')+' · path '+(b.s>10?'B':'A')+' slot '+(b.s>10?b.s-10:b.s)+(cat?'':' · model '+b.m));
 const sw=$('psw');sw.hidden=!!b.x;sw.onclick=()=>toggle(b);renderEditorHead();
 $('pmodel').hidden=!!b.x;$('pmodel').onclick=()=>pickModel(b.s,true);
 const si=snapInfo(b),sig=[b.s,b.m,b.m2,b.v.length,!!cat,!!ctl,si?si.ps.map(c=>c[1]).join():''].join('|');
 if(e._sig===sig){for(const w of e.querySelectorAll('.knob'))fill(w,b,+w.id.slice(1));return}
 if(String(e._sig).split('|')[0]!=b.s)e.scrollTop=0;e._sig=sig;e.innerHTML='';
 if(si&&si.ps.length){const n=E('div','pnote');n.innerHTML='Settings marked <b style="color:var(--ac)">S</b> have their own value in each snapshot; a change here goes to the snapshot you\'re on. <button>Compare</button>';n.querySelector('button').onclick=openCmp;e.append(n)}
 const ks=E('div','knobs');e.append(ks);let h2=false;
 b.v.forEach((v,k)=>{if(hiddenP(b,k))return;if(k>=64&&!h2){h2=true;ks.append(E('div','khead',model(b.m2).n))}ks.append(control(b,k))});
 requestAnimationFrame(fitPanel)}
const A0=135,A1=405;
function arc(a0,a1,r){const p=a=>[36+r*Math.cos(a*Math.PI/180),36+r*Math.sin(a*Math.PI/180)];const[s,e]=[p(a0),p(a1)];return`M${s[0].toFixed(2)} ${s[1].toFixed(2)}A${r} ${r} 0 ${a1-a0>180?1:0} 1 ${e[0].toFixed(2)} ${e[1].toFixed(2)}`}
const TRK=arc(A0,A1,28);
function control(b,k){const m=meta(b,k),w=E('div','knob'+(scCtl(b.s,k)?' snapc':''));w.id='k'+k;w._m=m;const q=s=>w.querySelector(s),s0=b.s,B=()=>blk(s0)||b,cl=v=>Math.min(m.max,Math.max(m.min,v));
 if(m.vt==2){w.innerHTML='<div class="cw"><button class="sw"></button></div><div class="kl"></div><div class="kv"></div>';w._c=q('.sw');al(w._c,m.n);w._c.onclick=()=>{const c=B();setParam(c,k,!c.v[k])}}
 else if(m.vt==0&&m.max-m.min<=24){for(let i=m.min;i<=m.max;i++)if(fmt(m,i).length>3)K(w,'wd',1);w.innerHTML='<div class="cw step"><button>−</button><span class="sv"></span><button>+</button></div><div class="kl"></div>';w._sv=q('.sv');
  const[dn,up]=w.querySelectorAll('button');al(dn,m.n+' down');al(up,m.n+' up');
  const st=d=>{const c=B();setParam(c,k,cl(Math.round(c.v[k])+d))};dn.onclick=()=>st(-1);up.onclick=()=>st(1)}
 else{w.innerHTML='<svg viewBox="0 0 72 72" role="slider" tabindex="0"><path class="tr" d="'+TRK+'"/><path class="va"/><circle cx="36" cy="36" r="19"/><line class="ind" x1="36" y1="36" x2="36" y2="21"/></svg><div class="kl"></div><button class="kv"></button>';
  w._c=q('svg');w._va=q('.va');w._ind=q('.ind');al(w._c,m.n);knobDrag(w,B,k,m,cl);
  q('.kv').onclick=()=>{const c=B(),t=prompt(m.n+' ('+m.min+' … '+m.max+')',c.v[k]);if(t!==null&&t!==''&&!isNaN(+t))setParam(c,k,cl(+t))}}
 w._kv=q('.kv');q('.kl').textContent=m.n;
 if(m.df!=null){const r=E('button','rst');r.innerHTML=IC.reset;r.title='Back to default';al(r,m.n+': back to default');
  r.onclick=e=>{e.stopPropagation();resetParam(B(),k)};w.append(r);w._rs=r}
 fill(w,b,k);return w}
function fill(w,b,k){const m=w._m,v=b.v[k],t=fmt(m,v);if(w._kv)w._kv.textContent=t;
 if(m.vt==2){K(w._c,'on',!!v);ap(w._c,!!v)}
 else if(w._sv)w._sv.textContent=t;
 else{const f=m.max>m.min?Math.min(1,Math.max(0,(v-m.min)/(m.max-m.min))):0,a=A0+f*(A1-A0),r=a*Math.PI/180;
  w._va.setAttribute('d',f>0.003?arc(A0,a,28):'');w._ind.setAttribute('x2',(36+15*Math.cos(r)).toFixed(2));w._ind.setAttribute('y2',(36+15*Math.sin(r)).toFixed(2));w._c.setAttribute('aria-valuetext',t)}
 if(w._rs)w._rs.hidden=isDef(m,v)}
function updateParam(b,k){const w=$('k'+k);if(w&&w._m)fill(w,b,k)}
function setParam(b,k,v){b.v[k]=v;scVal(b.s,k,v);updateParam(b,k);send({t:'param',s:b.s,k,v});edited()}
function resetParam(b,k){const m=meta(b,k);if(m.df==null)return;const v=m.vt==2||typeof b.v[k]=='boolean'?!!m.df:m.vt==0?Math.round(m.df):+m.df;
 kd={s:b.s,k,t:now()};setParam(b,k,v);toast(m.n+' back to '+fmt(m,v))}
function knobDrag(w,B,k,m,cl){const svg=w._c;let b,y0,v0,last=0,timer;
 const push=()=>{last=now();send({t:'param',s:b.s,k,v:b.v[k]})};
 svg.onpointerdown=e=>{try{svg.setPointerCapture(e.pointerId)}catch(_){}b=B();y0=e.clientY;v0=b.v[k];K(w,'active',1);kd={s:b.s,k,t:now()}};
 svg.onpointermove=e=>{if(y0==null)return;let v=cl(v0+(y0-e.clientY)/220*(m.max-m.min)*(e.shiftKey?.2:1));if(m.vt==0)v=Math.round(v);
  b.v[k]=v;scVal(b.s,k,v);kd.t=now();updateParam(b,k);clearTimeout(timer);if(now()-last>45)push();else timer=setTimeout(push,50)};
 svg.onpointerup=svg.onpointercancel=()=>{if(y0==null)return;y0=null;K(w,'active',0);clearTimeout(timer);push();kd.t=now();edited()};
 svg.onkeydown=e=>{const d={ArrowUp:1,ArrowRight:1,ArrowDown:-1,ArrowLeft:-1}[e.key];if(!d)return;e.preventDefault();const c=B(),v=c.v[k]+d*(m.vt==0?1:(m.max-m.min)/100*(e.shiftKey?10:1));
  setParam(c,k,cl(m.vt==0?Math.round(v):v))}}
)HTML"
// Snapshot comparison: one column per snapshot, a row for each block that switches on or off and
// for each setting with its own value per snapshot. A bar under each value shows where it sits
// in its range.
R"HTML(function openCmp(){if(!P||!P.have)return;renderCmp();op('cmpSheet')}
function renderCmp(){const e=$('cmpBody'),all=$('cmpAll').checked;e.innerHTML='';
 if(!P||!P.have)return;if(!P.sc){e.innerHTML='<div class="msg">The bridge has no snapshot details for this preset.</div>';return}
 const g=E('div','cgrid'),cs=P.snap,cell=(t,c)=>{const d=E('div',c,t);g.append(d);return d};g.style.gridTemplateColumns='minmax(72px,1.25fr) repeat('+P.snaps.length+',minmax(0,1fr))';
 cell('','ch rl');P.snaps.forEach((n,i)=>{const h=E('button','ch'+(i==cs?' cur':''));h.innerHTML='<small>'+(i+1)+'</small>';h.append(snapName(n,i));h.title='Switch to '+snapName(n,i);ap(h,i==cs);h.onclick=()=>selSnap(i);g.append(h)});
 let rows=0;
 for(const b of P.blocks.slice().sort((x,y)=>x.s-y.s).concat(P.io||[])){const si=snapInfo(b);if(!si)continue;
  const varies=!b.x&&si.varies,pd=si.ps.filter(c=>c[2].some(v=>!near(v,c[2][0],meta(b,c[1]))));
  if(!(all?(!b.x||si.ps.length):(varies||pd.length)))continue;rows++;
  const h=E('button','bh',b.x?ION[b.x]:bname(b));h.style.setProperty('--c',COL[model(b.m).c]||'#888');h.onclick=()=>{closeSheets();openBlock(b.s)};g.append(h);
  if(!b.x&&(all||varies)){cell('On / off','rl');si.on.forEach((o,i)=>cell(o?'On':'Off',(i==cs?'cur ':'')+(o!=si.on[cs]?'df ':'')+(o?'':'poff')))}
  for(const c of all?si.ps:pd){const m=meta(b,c[1]),bool=typeof b.v[c[1]]=='boolean';cell(m.n,'rl');
   c[2].forEach((v,i)=>{const d=cell(fmt(m,bool?!!v:v),(i==cs?'cur ':'')+(near(v,c[2][cs],m)?'':'df ')+(m.vt==1&&m.max>m.min?'v':''));
    if(m.vt==1&&m.max>m.min)d.style.setProperty('--f',Math.min(100,Math.max(0,(v-m.min)/(m.max-m.min)*100))+'%')})}}
 if(!rows){e.append(E('div','msg','All four snapshots sound the same: no block switches on or off, and no setting changes between them.'));return}
 e.append(g)}
$('cmpAll').onchange=renderCmp;$('cmpBtn').onclick=openCmp;
function renderList(){const f=$('filter').value.toLowerCase(),e=$('plist');e.innerHTML='';
 presets.forEach((n,i)=>{if(f&&!n.toLowerCase().includes(f))return;const b=E('button',P&&P.pos==i?'cur':'');
  b.innerHTML='<span class="n">'+(i+1)+'</span><span></span>';b.lastChild.textContent=n||'(empty)';
  b.onclick=()=>pickPreset(i);e.append(b)})}
)HTML"
// Stored presets: Manage -> tap a preset -> rename / copy over / swap. Every write sends the
// name this page shows for the target ("expect"); the bridge refuses if the slot holds
// something else, and keeps what it replaces in the history.
R"HTML(let manage=false,pmode=null,actPos=-1;const Q=s=>'“'+s+'”';
function renderPick(){const h=$('pickHint');K($('manageBtn'),'on',manage||!!pmode);
 if(pmode){h.hidden=false;h.textContent=(pmode.act=='copy'?'Copy ':'Swap ')+(pmode.from+1)+' '+Q(presets[pmode.from])+(pmode.act=='copy'?' over which preset?':' with which preset?')}
 else if(manage){h.hidden=false;h.textContent='Tap a preset to rename, copy or swap it.'}else h.hidden=true}
function pickPreset(i){
 if(pmode){const a=pmode;pmode=null;manage=false;renderPick();if(i==a.from)return;
  if(a.act=='copy'){if(confirm('Copy '+(a.from+1)+' '+Q(presets[a.from])+' over '+(i+1)+' '+Q(presets[i])+'?\n\n'+Q(presets[i])+' is replaced. You can undo this in Settings.'))send({t:'pcopy',pos:a.from,to:i,expect:presets[i]})}
  else if(confirm('Swap '+(a.from+1)+' '+Q(presets[a.from])+' and '+(i+1)+' '+Q(presets[i])+'?'))send({t:'pswap',pos:a.from,to:i,expect:presets[a.from],name:presets[i]});
  closeSheets();return}
 if(manage){T('aTitle',(i+1)+' '+presets[i]);actPos=i;op('actSheet');return}
 select(i);closeSheets()}
$('manageBtn').onclick=()=>{if(pmode)pmode=null;else manage=!manage;renderPick()};
$('aRename').onclick=()=>{const i=actPos,o=presets[i];const n=prompt('New name for '+(i+1)+' '+Q(o)+' (up to 16 characters)',o);closeSheets();manage=false;renderPick();
 if(n&&n.trim()&&n.trim()!=o)send({t:'prename',pos:i,name:n.trim().slice(0,16),expect:o})};
$('aCopy').onclick=()=>{pmode={act:'copy',from:actPos};K($('actSheet'),'open',0);renderPick();renderList()};
$('aSwap').onclick=()=>{pmode={act:'swap',from:actPos};K($('actSheet'),'open',0);renderPick();renderList()};
function openSave(){if(!P||!P.have)return;$('sName').value=P.name||'';const s=$('sTo');s.innerHTML='';
 presets.forEach((n,i)=>{const o=E('option',0,(i+1)+'  '+n+(i==P.pos?'  (loaded)':''));o.value=i;s.append(o)});s.value=P.pos;noteSave();op('saveSheet')}
function noteSave(){const i=+$('sTo').value;T('sNote','Replaces '+(i+1)+' '+Q(presets[i])+'. You can undo this in Settings.')}
$('sTo').onchange=noteSave;
$('sGo').onclick=()=>{const i=+$('sTo').value,n=$('sName').value.trim().slice(0,16)||presets[i];
 if(i!=P.pos&&!confirm('Save into '+(i+1)+' '+Q(presets[i])+'? That preset is replaced.'))return;send({t:'psave',pos:i,name:n,expect:presets[i]});closeSheets()};
)HTML"
// History: the bridge stores a short note per change ("save over (as X)", "set Tempo", "undo #12");
// these turn them into sentences. The second entry of a swap belongs to the first and is not listed.
R"HTML(function lc1(s){return s.charAt(0).toLowerCase()+s.slice(1)}
function udesc(u,all,depth){const w=u.what||'',pn='preset '+((u.pos|0)+1),nm=Q(u.name||'(empty)');let m;
 if(m=/^undo #(\d+)$/.exec(w)){const o=all.find(x=>x.seq==+m[1]);return'Undid: '+(o&&(depth|0)<3?lc1(udesc(o,all,(depth|0)+1)):'an older change that is no longer listed')}
 if(u.kind=='preset'){
  if(m=/^save over \(as (.*)\)$/.exec(w))return m[1]==u.name?'Saved changes to '+pn+' '+nm:'Saved '+Q(m[1])+' into '+pn+', replacing '+nm;
  if(m=/^rename to (.*)$/.exec(w))return'Renamed '+pn+' '+nm+' to '+Q(m[1]);
  if(m=/^copy of (\d+) over it$/.exec(w))return'Copied preset '+m[1]+' over '+pn+' '+nm;
  if(m=/^swap with (\d+)$/.exec(w))return'Swapped '+pn+' '+nm+' with preset '+m[1];
  if(w=='restore from file')return'Loaded a preset file into '+pn+', replacing '+nm;
  return'Changed '+pn+' '+nm+' ('+w+')'}
 if(u.kind=='ir'){const s='IR '+u.slot;
  if(/^import IR/.test(w))return u.name?'Imported '+s+', replacing '+Q(u.name):'Imported '+s+' into an empty slot';
  if(/^delete IR/.test(w))return'Deleted '+s+(u.name?' '+Q(u.name):'');
  return'Changed '+s+' ('+w+')'}
 const g=gname(u.id)||(/^set (.+)$/.exec(w)||[])[1]||'a global setting';return'Changed '+g+' (it was '+glabel(u.id,u.old)+')'}
function loadUndo(){return fetch('/api/undo').then(r=>r.json()).then(j=>{const e=$('undoList');e.innerHTML='';const l=j.list||[];
 if(!l.length){e.innerHTML='<p>Nothing yet.</p>';return}
 l.filter(u=>u.group==null||u.group==u.seq).slice(0,20).forEach(u=>{const r=E('div','urow'+(u.undone?' done':'')),d=udesc(u,l),t=E('span',0,d);
  if(u.undone)t.append(E('small',0,'Undone'));r.append(t);
  if(!u.undone){const b=E('button','mini','Undo');b.onclick=()=>{if(confirm('Undo this?\n\n'+d))send({t:'undo',seq:u.seq})};r.append(b)}
  e.append(r)})}).catch(()=>{})}
$('undoBtn').onclick=()=>{if(confirm('Undo the last change?'))send({t:'undo',seq:0})};
function loadGlobals(){const e=$('globList');if(!e.children.length)e.innerHTML='<p>Reading…</p>';return fetch('/api/globals').then(r=>r.json()).then(j=>{e.innerHTML='';
 let grp='';(j.globals||[]).forEach(g=>{if(g.group!=grp){grp=g.group;e.append(E('h4','ghead',grp))}
  const r=E('div','grow'),t=E('span',0,g.name);
  if(g.choices){const s=E('select');al(s,g.name);g.choices.forEach((c,k)=>{const o=E('option',0,c);o.value=k;s.append(o)});
   const cur=g.value==null?-1:g.type=='bool'?(g.value?1:0):g.value-g.min;s.value=cur;if(g.value==null)s.disabled=true;
   s.onchange=()=>{const k=+s.value;if(!confirm(g.name+': '+g.choices[cur]+' → '+g.choices[k]+'?')){s.value=cur;return}send({t:'gset',id:g.id,v:g.type=='bool'?k==1:g.min+k})};
   r.append(t,s);e.append(r);return}
  const off=/Cut$/.test(g.name)&&(g.value<=19.95||g.value>=20050),v=E('b',0,g.value==null?'?':off?'Off':(+g.value.toFixed(2))+(g.unit?' '+g.unit:''));
  const b=E('button','mini','Change');al(b,'Change '+g.name);
  b.onclick=()=>{const n=prompt(g.name+' ('+g.min+' to '+g.max+(g.unit?' '+g.unit:'')+')',g.value);if(n==null||n.trim()=='')return;const x=parseFloat(n);
   if(isNaN(x)||x<g.min||x>g.max)return toast('Use a number from '+g.min+' to '+g.max);send({t:'gset',id:g.id,v:x})};
  r.append(t,v,b);e.append(r)});
 GN={};GD={};(j.globals||[]).concat(j.settings||[]).forEach(g=>GN[g.id]=g.name);(j.globals||[]).forEach(g=>GD[g.id]=g);
 if(j.settings&&j.settings.length){const d=E('details');d.append(E('summary',0,'All device settings ('+j.settings.length+', read-only)'));
  j.settings.forEach(g=>{const r=E('div','urow'),t=E('span',0,g.name.replace(/([a-z0-9])([A-Z])/g,'$1 $2').replace(/([A-Z]+)([A-Z][a-z])/g,'$1 $2'));
   const v=E('b',0,typeof g.value=='boolean'?(g.value?'On':'Off'):typeof g.value=='number'&&!Number.isInteger(g.value)?+g.value.toFixed(3):g.value);r.title='id '+g.id;r.append(t,v);d.append(r)});e.append(d)}
 else if(j.note)e.append(E('p',0,j.note))}).catch(()=>{e.innerHTML='<p>Could not read them.</p>'}).finally(loadUndo)}
let GN={},GD={};function gname(id){return GN[id]}
function glabel(id,v){const g=GD[id];if(g&&g.choices){const k=g.type=='bool'?(v?1:0):v-g.min;if(g.choices[k]!=null)return g.choices[k]}
 if(typeof v=='boolean')return v?'On':'Off';const x=typeof v=='number'&&!Number.isInteger(v)?+v.toFixed(2):v;return x+(g&&g.unit?' '+g.unit:'')}
function renderIrs(){const e=$('irList'),s=$('irSlot');e.innerHTML='';
 if(!IRS.loaded){e.innerHTML='<p>Reading…</p>';return}sum(5,IRS.length+' stored');if(!IRS.length)e.innerHTML='<p>No IRs stored.</p>';
 IRS.forEach(x=>{const r=E('div','urow'),b=E('button','mini','Delete');al(b,'Delete IR '+x.slot);b.onclick=()=>irDelete(x);r.append(E('span',0,x.slot+'  '+x.name),b);e.append(r)});
 const keep=s.value;s.innerHTML='';let first=0;for(let i=1;i<=128;i++){const r=IRS.find(x=>x.slot==i);if(!r&&!first)first=i;const o=E('option',0,'Into slot '+i+(r?' (replaces '+r.name+')':' (empty)'));o.value=i;s.append(o)}
 s.value=keep&&!IRS.find(x=>x.slot==+keep)?keep:String(first||1)}
)HTML"
// POST to the bridge; offers to go ahead anyway when presets use the IR (force=1).
R"HTML(async function irPost(url,body,what){toast(what+'…');for(const force of[0,1]){const r=await fetch(url+(force?'&force=1':''),{method:'POST',headers:{'Content-Type':'application/octet-stream'},body});const t=(await r.text()).trim();
  if(r.ok){toast(t);loadIrs();return true}if(!force&&/use IR/.test(t)&&confirm(t.replace(/ \(force to go ahead\)/,'')+'. Those presets would lose this IR. Go ahead anyway?'))continue;toast(t);return false}}
function irDelete(x){if(confirm('Delete IR '+x.slot+' '+Q(x.name)+'? You can undo this in Settings.'))irPost('/api/irs/delete?slot='+x.slot+'&expect='+encodeURIComponent(x.name),'','Checking the presets')}
$('irBtn').onclick=async()=>{const f=$('irFile').files[0];if(!f)return toast('Pick a .wav file first');const slot=+$('irSlot').value,cur=IRS.find(x=>x.slot==slot);
 let name=prompt('Name for the IR',f.name.replace(/\.[^.]+$/,'').replace(/[^\x20-\x7e]/g,'').slice(0,63));if(name==null)return;name=name.replace(/[^\x20-\x7e]/g,'').trim().slice(0,63);if(!name)return toast('The IR needs a name');
 if(cur&&!confirm('Replace IR '+slot+' '+Q(cur.name)+'? You can undo this in Settings.'))return;
 let smp;try{const ctx=new OfflineAudioContext(1,2048,48000);const buf=await ctx.decodeAudioData(await f.arrayBuffer());smp=new Float32Array(2048);smp.set(buf.getChannelData(0).subarray(0,2048))}catch(_){return toast('Could not read that file as audio')}
 irPost('/api/irs?slot='+slot+'&name='+encodeURIComponent(name)+'&expect='+encodeURIComponent(cur?cur.name:''),smp.buffer,cur?'Checking the presets':'Importing')};
function select(i){if(!presets.length&&!P)return;const n=presets.length||128;i=(i+n)%n;if(dirty&&!confirm('This preset has changes that are not saved. Load another one anyway?'))return;
 send({t:'select',pos:i});if(P){P.loading=true;P.pos=i;renderPreset()}}
function loadCat(){if(loadCat.busy)return;loadCat.busy=1;fetch('/catalog.json').then(r=>r.ok?r.json():null).then(j=>{if(j&&j.m){cat=j.m;ctl=j.d||null;renderAll();renderStatus()}}).catch(()=>{}).finally(()=>loadCat.busy=0)}
const NOADD={io:1,fixed:1,cabmicirswithpan:1};let pick=null;
function pickModel(s,replace){if(!cat)return toast('The model list is not on the bridge yet');pick={s,replace};T('mTitle',(replace?'Change the model in path ':'Add a block in path ')+(s>10?'B':'A')+' slot '+(s>10?s-10:s));
 $('mfilter').value='';renderModels();op('modelSheet');$('mlist').scrollTop=0}
function renderModels(){const f=$('mfilter').value.toLowerCase(),e=$('mlist');e.innerHTML='';const by={};
 for(const id in cat){const m=cat[id];if(NOADD[m.c])continue;const nm=m.n+(m.s?' (stereo)':'');if(f&&!(nm.toLowerCase().includes(f)||(CATN[m.c]||m.c).toLowerCase().includes(f)))continue;(by[m.c]=by[m.c]||[]).push([nm,+id])}
 let n=0;const fr=document.createDocumentFragment();for(const c of Object.keys(by).sort((a,b)=>(CATN[a]||a).localeCompare(CATN[b]||b))){const h=E('div','mcat',CATN[c]||c);h.style.borderLeft='3px solid '+(COL[c]||'#888');fr.append(h);
  by[c].sort((a,b)=>a[0].localeCompare(b[0])).forEach(([nm,id])=>{if(++n>400)return;const b=E('button',0,nm);
   b.onclick=()=>{send(pick.replace?{t:'model',s:pick.s,m:id}:{t:'add',s:pick.s,m:id});edited();closeSheets()};fr.append(b)})}
 e.append(fr);if(!n)e.innerHTML='<div class="msg">No models match.</div>'}
$('saveBtn').onclick=openSave;
$('discBtn').onclick=()=>{if(!P||!dirty||!confirm(`Throw away the unsaved changes to "${P.name||'this preset'}" and reload it?`))return;dirty=false;renderSaveBtn();closePanel();send({t:'select',pos:P.pos});P.loading=true;renderPreset();toast('Changes discarded')};
$('pcbBtn').onclick=()=>usbAct($('pcbBtn').dataset.a);$('pcRel').onclick=()=>usbAct($('pcRel').dataset.a);
$('pcAuto').onclick=()=>pcPost({autorel:status.autorel?0:1});$('pcStart').onclick=()=>pcPost({autostart:status.autostart?0:1});
$('pcLan').onclick=()=>pcPost({lan:status.lan?0:1});$('pcNewTok').onclick=()=>{if(confirm('Make a new link? Devices that use the old one have to open the new one.'))pcPost({newtoken:1})};
$('mcpSw').onclick=async()=>{const on=status.mcp===false;status.mcp=on;renderStatus();try{const r=await fetch('/api/mcp',{method:'POST',body:new URLSearchParams({on:on?1:0})});if(!r.ok)throw 0;toast(on?'MCP turned on':'MCP turned off')}catch(e){status.mcp=!on;renderStatus();toast('Could not change MCP')}};
qa('[data-copy]').forEach(b=>b.onclick=e=>{e.preventDefault();const i=$(b.dataset.copy);i.focus();i.select();let ok=false;try{ok=document.execCommand('copy')}catch(x){}if(ok)return toast('Copied');toast('Selected: copy it from the menu');navigator.clipboard&&navigator.clipboard.writeText(i.value).then(()=>toast('Copied'),()=>{})});
$('pclose').onclick=()=>closePanel();
$('mfilter').oninput=renderModels;
function closeSheets(){qa('.sheet').forEach(s=>K(s,'open',0))}
$('openList').onclick=()=>{manage=false;pmode=null;renderPick();renderList();op('listSheet');const c=$('plist').querySelector('.cur');if(c)c.scrollIntoView({block:'center'})};
$('prev').onclick=()=>P&&select(P.pos-1);$('next').onclick=()=>P&&select(P.pos+1);
$('setBtn').onclick=()=>{renderStatus();setPage(-1);op('setSheet')};
$('setBack').onclick=()=>setPage(-1);
$('filter').oninput=renderList;$('refresh').onclick=()=>{send({t:'refresh'});toast('Re-reading…')};
qa('.sheet').forEach(s=>{s.setAttribute('role','dialog');s.setAttribute('aria-modal','true');s.onclick=e=>{if(e.target==s||e.target.closest('[data-close]'))closeSheets()}});
document.addEventListener('keydown',e=>{if(e.key=='Escape'){if(isOpen('setSheet')&&!$('setBack').hidden)setPage(-1);else if(document.querySelector('.sheet.open'))closeSheets();else if(isOpen('panel'))closePanel()}});
addEventListener('resize',fitPanel);
$('fwBtn').onclick=async()=>{const f=$('fw').files[0];if(!f)return toast('Choose a .bin file first');const fd=new FormData();fd.append('firmware',f);toast('Uploading…');
 try{const r=await fetch('/update',{method:'POST',body:fd});const t=(await r.text()).trim();toast(r.ok?'Updated, restarting…':t||'Update failed')}catch(e){toast('Upload failed')}};
setPage(-1);renderAll();loadCat();connect();
</script></body></html>)HTML";
