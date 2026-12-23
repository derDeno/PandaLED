'use strict';
const $ = id => document.getElementById(id);
const app = $('app');
const esc = s => String(s ?? '').replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const hex = n => '#' + n.toString(16).padStart(6,'0');
const rgb = v => parseInt(v.slice(1),16);
const duration = s => [Math.floor(s/3600), Math.floor(s/60)%60, s%60].map(n=>String(n).padStart(2,'0')).join(':');
const icons = {
 power:'M12 2v10M6.4 5.2a9 9 0 1 0 11.2 0',
 home:'M3 10 12 3 21 10V21H15V14H9V21H3Z',logs:'M5 5h14M5 12h14M5 19h8',
 info:'M12 11v6M12 7v.1 M22 12a10 10 0 1 1-20 0 10 10 0 1 1 20 0',
 settings:'M3 6h5m5 0h8M3 18h10m5 0h3M8 3h5v6H8zM13 15h5v6h-5z',
 test:'M6 3l14 9-14 9z',wifi:'M2 8q10-9 20 0M5 12q7-6 14 0M8 16q4-3 8 0M12 20v.1',
 profile:'M8 17v-2a7 7 0 1 1 8 0v2zM9 21h6M12 17v-5l-2-2m2 2 2-2',
 update:'M12 16V3M7 8l5-5 5 5M3 15v6h18v-6',
 download:'M12 3v13m-5-5 5 5 5-5M3 16v5h18v-5',
 backup:'M3 11a9 9 0 1 1 2 7M3 5v6h6M12 17V8m-4 4 4-4 4 4',
 device:'M5 5h14v14H5zM9 9h6v6H9zM8 2v3m8-3v3M8 19v3m8-3v3M2 8h3m-3 8h3m14-8h3m-3 8h3',
 security:'M5 10h14v11H5zM8 10V7a4 4 0 0 1 8 0v3M12 14v3',
 restart:'M3 4v6h6M3.3 10a9 9 0 1 1 1.8 8',
 logout:'M10 3H4v18h6M9 12h12m-5-5 5 5-5 5',
 printer:'M6 8V3h12v5M6 17H3V8h18v9h-3M6 13h12v8H6z',
 events:'M2 12h5l3-9 4 18 3-9h5',arrow:'m9 6 6 6-6 6',back:'m15 6-6 6 6 6',
 moon:'M21 13A9 9 0 0 1 11 3a9 9 0 1 0 10 10z',
 sun:'M17 12a5 5 0 1 1-10 0 5 5 0 1 1 10 0M12 2v2m0 16v2M2 12h2m16 0h2M5 5l1 1m12 12 1 1M5 19l1-1M18 6l1-1'
};
const icon = name => `<svg aria-hidden="true" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.85" stroke-linecap="round" stroke-linejoin="round"><path d="${icons[name]}"/></svg>`;
const nav = {home:'Übersicht',logs:'Protokoll',info:'Info',settings:'Einstellungen'};
const pages = {
 device:'Gerät',wifi:'WLAN',security:'Sicherheit',
 profile:'Lichtprofil',test:'Test',printer:'Drucker',events:'Ereignisse',
 backup:'Datensicherung',update:'Firmware-Update'
};
const labels = ['R','G','B','WW','CW'];
const terminals = [...labels,'Nicht belegt'];
const towerRoles = ['Rot','Gelb','Grün','Summer'];
const towerPins = s => [...s.lamps,s.buzzerPin];
const deviceName = s => s.mode==='tower'?'Signalsäule':'RGB+CCT-Streifen';
const mapping = s => {
 const tower=s.mode==='tower';
 const roles=tower?towerRoles:labels;
 const pins=tower?towerPins(s):s.channels;
 return roles.map((name,i)=>name+' → '+terminals[pins[i]]).join(', ');
};
const actions = ['Keine Aktion','WLED umschalten','Analog umschalten','Beide umschalten','Alles aus','Neustart'];
const button = (text,action,style='') => `<button type="button" class="${style}" data-action="${action}">${text}</button>`;
const cmd = (text,value,style='') => `<button type="button" class="${style}" data-command="${value}">${text}</button>`;
const input = (label,id,value='',type='text',attrs='') => `<label>${label}<input type="${type}" id="${id}" value="${esc(value)}" ${attrs}></label>`;
const number = (label,id,value,min,max) => input(label,id,value,'number',`required inputmode="numeric" min="${min}" max="${max}"`);
const flag = (label,id,checked) => `<label class="check"><input id="${id}" type="checkbox" ${checked?'checked':''}>${label}</label>`;
const select = (label,id,values,index) => `<label>${label}<select id="${id}">${values.map((v,i)=>`<option value="${i}" ${i===index?'selected':''}>${v}</option>`).join('')}</select></label>`;
const rows = obj => Object.entries(obj).map(([k,v])=>`<div><dt>${k}</dt><dd>${esc(v)}</dd></div>`).join('');
const list = obj => `<dl>${rows(obj)}</dl>`;
const admin = () => input('Neues Admin-Passwort (mindestens 4 Zeichen)','admin','','password','required minlength="4" maxlength="96" autocomplete="new-password"') + input('Passwort bestätigen','repeat','','password','required autocomplete="new-password"');
let signedIn=false, page='', cfg, state, portal, timer, toastTimer, pending=false, imported, logs=[], busy=false;
function theme(t) {
 document.documentElement.dataset.theme=t;
 $('theme').innerHTML=icon(t==='dark'?'sun':'moon');
}
theme(matchMedia('(prefers-color-scheme: dark)').matches?'dark':'light');
try { if(localStorage.scheme) theme(localStorage.scheme) } catch {}
$('theme').onclick=()=>{
 theme(document.documentElement.dataset.theme==='dark'?'light':'dark');
 try { localStorage.scheme=document.documentElement.dataset.theme } catch {}
};
function toast(text, error=false) {
 clearTimeout(toastTimer);
 $('toast').hidden=false;
 $('toast').className=error?'error':'';
 $('toast').textContent=text;
 toastTimer=setTimeout(()=>$('toast').hidden=true,error?6500:3000);
}
async function api(path, body={}, timeout=15000) {
 const controller=new AbortController();
 const deadline=setTimeout(()=>controller.abort(),timeout);
 let res,data;
 try{
    res=await fetch('/api/'+path,{method:'POST',headers:{'X-Panda':'LED','Content-Type':'application/json'},body:JSON.stringify(body),signal:controller.signal});
    data=await res.json();
 }catch{
    throw Error('PandaLED antwortet nicht. Prüfe die WLAN-Verbindung und versuche es erneut.');
 }finally{clearTimeout(deadline)}
 if(res.status===401 && page!=='login') { signedIn=false; login() }
 if(!res.ok) throw Error(data.error||'Anfrage fehlgeschlagen');
 return data;
}
function replacePage(name,html) {
 $('picker')?.close();
 $('decision')?.close();
 app.removeAttribute('aria-busy');
 clearTimeout(timer);
 page=name;
 $('nav').innerHTML=nav[page]||pages[page]?Object.entries(nav).map(([k,v])=>`<a href="#${k}" class="${k===(pages[name]?'settings':name)?'active':''}">${icon(k)}${v}</a>`).join(''):'';
 app.innerHTML=html;
 window.scrollTo(0,0);
}
function ask(title,message,accept,{symbol='info',danger=false,reset=false}={}){
 const dialog=document.createElement('dialog');
 dialog.id='decision';
 dialog.setAttribute('aria-labelledby','decisionTitle');
 dialog.setAttribute('aria-describedby','decisionBody');
 dialog.innerHTML=`<form class="stack" method="dialog">
   <span class="icon">${icon(symbol)}</span>
   <h2 id="decisionTitle">${esc(title)}</h2>
   <p id="decisionBody">${esc(message)}</p>
   ${reset?input('Zur Bestätigung RESET eingeben','resetWord','','text','autocomplete="off" spellcheck="false" autocapitalize="characters" autofocus'):''}
   <div class="row"><button type="button" id="cancelDecision" ${reset?'':'autofocus'}>Abbrechen</button>
   <button id="acceptDecision" value="accept" class="${danger?'destructive':'primary'}" ${reset?'disabled':''}>${esc(accept)}</button></div>
 </form>`;
 document.body.append(dialog);
 const word=$('resetWord'), submit=$('acceptDecision');
 if(word)word.oninput=()=>{submit.disabled=word.value!=='RESET'};
 $('cancelDecision').onclick=()=>dialog.close();
 return new Promise(resolve=>{
    dialog.onclose=()=>{
       dialog.remove();
       resolve(dialog.returnValue==='accept' && (!reset||word.value==='RESET'));
    };
    dialog.showModal();
 });
}
async function progress(button,label,work){
 const original=button.textContent;
 button.disabled=true;
 button.setAttribute('aria-busy','true');
 button.textContent=label;
 try{return await work()}
 finally{
    button.disabled=false;
    button.removeAttribute('aria-busy');
    button.textContent=original;
 }
}
function login() {
 replacePage('login',`<form class="card narrow" id="login"><span class="icon">${icon('security')}</span><h1>Anmelden</h1><p>Du bleibst in diesem Browser angemeldet. Auf gemeinsam genutzten Geräten kannst du dich unter Einstellungen abmelden.</p>${input('Admin-Passwort','admin','','password','required autocomplete="current-password"')}<button class="primary">Anmelden</button><small>Passwort vergessen? Halte den seitlichen Button 10 Sekunden lang gedrückt. Verbinde dich dann mit dem Setup-WLAN und richte einen neuen Zugang ein.</small></form>`);
}
function setupUI() {
 replacePage('setup',`<div class="stack narrow"><form id="trial" class="card">
 <small class="step">Schritt 1 von 2</small><h1>WLAN einrichten</h1>
 <p>Wähle ein 2,4-GHz-Netz. Bleib bis zum Speichern mit ${esc(portal.ap)} verbunden.</p>
 ${portal.temporary?'<p class="note">Ohne Speichern kehrt das Gerät nach zehn Minuten ins bisherige WLAN zurück.</p>':''}
 <div class="row"><label class="grow">Gefundene Netzwerke<select id="networks"><option value="">Manuell eingeben</option></select></label>${button('Suchen','scan')}</div>
 ${input('Netzwerkname (SSID)','ssid',portal.ssid,'text','required maxlength="32" autocomplete="off"')}
 ${input('WLAN-Passwort','wifiPass','','password','maxlength="63" autocomplete="off"')}
 ${flag('Passwort anzeigen','showPass',false)}
 <button class="primary" id="try">Verbindung testen</button><div id="result" role="status"></div>${button('Zurück','setup-start')}</form>
 <form hidden class="card" id="finish"><small class="step">Schritt 2 von 2</small><h2>Zugang einrichten</h2><p>Mit diesem Passwort meldest du dich künftig bei PandaLED an.</p>${admin()}<button class="primary">Speichern und neu starten</button></form></div>`);
 $('networks').onchange=()=>{ $('ssid').value=$('networks').value; $('wifiPass').value=''; invalidate() };
 $('showPass').onchange=()=>$('wifiPass').type=$('showPass').checked?'text':'password';
 $('ssid').oninput=$('wifiPass').oninput=invalidate;
 scan().catch(e=>toast(e.message,true));
 function invalidate(){$('finish').hidden=true;$('result').textContent='';$('try').textContent='Verbindung testen'}
}
async function scan(){
 const select=$('networks'), test=$('try');
 select.disabled=test.disabled=true;
 let nets;
 try{
    nets=await progress($('trial').querySelector('[data-action=scan]'),'Suche …',()=>api('scan'));
 }finally{select.disabled=test.disabled=false}
 if(!select.isConnected)return;
 select.length=1;
 const seen=new Set();
 for(const net of nets) if(!seen.has(net.ssid)){
    select.add(new Option(`${net.ssid} (${net.rssi} dBm${net.locked?'':', offen'})`,net.ssid));
    seen.add(net.ssid);
 }
}
const credentials = ()=>({ssid:$('ssid').value,password:$('wifiPass').value});
async function testWifi(wifi,status){
 const start=Date.now();
 const update=()=>{status.textContent='Bleib mit dem Setup-WLAN verbunden. Wartezeit '+Math.floor((Date.now()-start)/1000)+' s.'};
 update();
 const clock=setInterval(update,1000);
 try{
    await api('try',wifi,8000);
    while(Date.now()-start<25000){
       await new Promise(resolve=>setTimeout(resolve,1000));
       // Switching the AP channel may briefly interrupt the phone's connection.
       try{portal=await api('hello',{},3500)}catch{continue}
       if(portal.trial==='ready' && portal.ssid===wifi.ssid)return;
       if(portal.trial==='failed' || portal.trial==='idle')break;
    }
    throw Error('Keine Verbindung. Prüfe den Netzwerknamen und das WLAN-Passwort oder wähle ein anderes WLAN.');
 }finally{clearInterval(clock)}
}
async function trial(){
 const form=$('trial'), result=$('result'), finish=$('finish');
 const wifi=credentials();
 finish.hidden=true;
 result.className='note';
 const controls=form.querySelectorAll('input,select,button[type=button]');
 controls.forEach(el=>el.disabled=true);
 try{
    await progress($('try'),'Verbindung wird getestet …',()=>testWifi(wifi,result));
    result.textContent='Verbunden mit '+portal.ssid+' ('+portal.ip+'). Richte jetzt deinen Zugang ein.';
    result.className='note success';
    $('try').textContent='Erneut testen';
    finish.hidden=false;
    result.scrollIntoView({block:'start'});
 }catch(e){
    result.className='note warn';
    result.textContent=e.message;
 }finally{controls.forEach(el=>el.disabled=false)}
}
function boardLinks(network){
 const addresses=[network.ip,network.host && network.host+'.local'].filter(Boolean);
 return addresses.map(a=>`<a href="http://${esc(a)}/">${esc(a)}</a>`).join(' oder ') || 'die IP-Adresse des Boards aus deinem Router';
}
function restarting(text, reconnect=false) {
 signedIn=false;
 replacePage('restart',`<div class="card narrow"><span class="icon">${icon('device')}</span><h1>PandaLED startet neu</h1><p>${text}</p>${reconnect?'<small class="working" role="status">Warte auf das Board …</small>':''}${button('Erneut verbinden','reload','primary')}</div>`);
 if(reconnect) timer=setTimeout(()=>location.reload(),8500);
}
const section = (name,body,more='')=>`${pages[name]?`<a href="#settings" class="back">${icon('back')}Einstellungen</a>`:''}<div class="title"><h1>${nav[name]||pages[name]}</h1>${more}</div>${body}`;
function settingsMenu(){
 const links=Object.entries(pages).map(([key,title])=>
    `<a href="#${key}">${icon(key)}<span>${title}</span>${icon('arrow')}</a>`
 ).join('');
 return `<div class="settingsMenu">${section('settings',`
 <div class="stack">
    <div class="settingsList">${links}</div>
    <div class="settingsList">
       ${button(icon('restart')+'Neustart','restart')}
       ${button(icon('logout')+'Abmelden','logout')}
    </div>
 </div>`)}</div>`;
}
function stripType(s){
 return (s.grb?'GRB':'RGB')+(s.rgbw?'W':'');
}
function lightControls() {
 const current=state.on?state.color:cfg.work;
 const w=state.on?state.white:cfg.workWhite;
 return `${stripDisplay()}
 ${colorInput('Lichtfarbe','color',current,w)}
 <label><span class="row between">Helligkeit<output id="level" for="brightness"></output></span>
 <input id="brightness" aria-label="Helligkeit in Prozent" type="range" min="1" max="100" value="${state.on?state.brightness:cfg.brightness}"></label>
 <div class="row">${button('Licht an','light','primary grow')}${cmd('Aus','strip off','grow')}</div>`;
}
function analogControls() {
 if(!cfg.analog)return '<p>Analogausgang im Lichtprofil deaktiviert.</p>';
 if((cfg.mode==='tower'?towerPins(cfg):cfg.channels).every(pin=>pin===5))
    return '<p>Keine Klemme belegt. <a href="#profile">Lichtprofil öffnen</a></p>';
 if(cfg.mode==='tower'){
    const lamps=['red','yellow','green'].map((value,i)=>{
       const color=['#ef495a','#ffbf27','#1cb27b'][i];
       return cfg.lamps[i]===5?'':cmd(`<i class="swatch" style="--lamp:${color}"></i>${towerRoles[i]}`,'tower '+value);
    }).join('');
    return `<div class="chips">${lamps}</div>
    ${cmd('Säule aus','analog off')}${cfg.buzzerPin!==5?`<hr><h3>Summer (${labels[cfg.buzzerPin]})</h3><div class="chips">${[1,2,3].map(n=>cmd(n+'×','beep '+n)).join('')}${cmd('Stopp','beep off')}</div><small>${cfg.beepMs} ms je Ton mit ${cfg.gapMs} ms Pause</small>`:''}`;
 }
 return `<div class="stack">${labels.map((v,i)=>cfg.channels[i]===5?'':input(v+' → '+labels[cfg.channels[i]],'pwm'+i,cfg.scene[i],'range','min="0" max="255"')).join('')}</div>${button('Kanäle setzen','pwm','primary')}${cmd('Aus','analog off')}`;
}
function stripDisplay(){
 return `<div class="stripDisplay">
 <div id="diodes" aria-hidden="true">${'<i></i>'.repeat(20)}</div>
 <small>${cfg.pixels} LEDs (${stripType(cfg)})</small></div>`;
}
function towerDisplay(){
 return `<div class="tower" aria-hidden="true">${['#f33b4c','#ffc322','#15d395'].map((c,i)=>`<i id="lamp${i}" style="--lamp:${c}"></i>`).join('')}</div>`;
}
function overview(){
 const tower=cfg.mode==='tower';
 const analog=!cfg.analog?'<p>Analogausgang deaktiviert</p>':tower?
    `<div class="towerStatus">${towerDisplay()}<div><strong id="lampState"></strong><small id="buzzerState"></small></div></div>`:
    `<div class="channels" id="channelLevels"></div>`;
 return section('home',`<div class="grid dashboard">
   <section class="card wide">
     <div class="row between">
       <div class="row"><span class="icon">${icon('printer')}</span><h2 id="printerName">Drucker</h2></div>
       <span class="state" id="printerSummary"></span>
     </div>
     <dl id="printerMetrics"></dl>
     <progress id="printProgress" aria-label="Druckfortschritt" max="100" hidden></progress>
   </section>
   <section class="card">
     <div class="row between"><h2>WLED</h2><span class="state" id="stripState"></span></div>
     ${stripDisplay()}
     <div class="row between quick"><small id="stripColor"></small>${cmd(icon('power')+'WLED aus','strip off')}</div>
   </section>
   <section class="card">
     <div class="row between"><h2>${tower?'Signalsäule':'RGB+CCT'}</h2><span class="state" id="analogState"></span></div>
     ${analog}
     <div class="row between quick"><small id="analogDetail"></small>${cfg.analog?cmd(icon('power')+(tower?'Säule aus':'Analog aus'),'analog off'):''}</div>
   </section>
 </div>`,cmd(icon('power')+'Alles aus','off','danger'));
}
function refreshOverview(on,color,white){
 $('stripColor').textContent=on?hex(color).toUpperCase()+(cfg.rgbw?' (W '+white+')':''):'Kein Licht';
 if(state.stripLock)$('stripColor').textContent='WLED gesperrt';
 else if(state.stripEvent)$('stripColor').textContent=eventNames[state.stripEvent]+' ('+$('stripColor').textContent+')';
 if(!cfg.analog)return;
 const level=pin=>state.levels[pin]||0;
 if(cfg.mode==='tower'){
    const lamps=cfg.lamps.map((pin,i)=>level(pin)?towerRoles[i]:'').filter(Boolean);
    $('lampState').textContent=state.towerBoot?'Startanimation':lamps.join(', ')||'Kein Signal';
    $('buzzerState').textContent=cfg.buzzerPin===5?'Kein Summer':state.buzzing||level(cfg.buzzerPin)?'Summer aktiv':'Summer aus';
    const count=cfg.lamps.filter(pin=>pin!==5).length;
    $('analogDetail').textContent=count===1?'1 Signalleuchte':count+' Signalleuchten';
 }else{
    const levels=cfg.channels.map((pin,i)=>pin===5?'':`<div><small>${labels[i]}</small><b>${Math.round(level(pin)*100/255)} %</b></div>`).filter(Boolean);
    $('channelLevels').innerHTML=levels.join('')||'<small>Keine Kanäle belegt</small>';
    $('analogDetail').textContent=levels.length===1?'1 Kanal':levels.length+' Kanäle';
 }
 if(state.analogEvent)$('analogDetail').textContent=eventNames[state.analogEvent];
}
function testPage(){
 const more=`<div class="row"><span id="remaining" class="sub"></span>${cmd('Alles aus','off','danger')}</div>`;
 return section('test',`<div class="stack">
 <p class="note">Jeder Test endet nach 20 Sekunden. Die Anzeige zeigt Sollwerte. Der Analogausgang benötigt eine DC-Versorgung. Verwende USB und DC getrennt.</p>
 <div class="grid"><section class="card"><div class="row between"><h2>WLED</h2><span class="state" id="stripState"></span></div>
 ${lightControls()}<div class="chips">${[['Rot','255 0 0'],['Grün','0 255 0'],['Blau','0 0 255'],[cfg.rgbw?'RGB-Weiß':'Weiß','255 255 255']].map(([label,v])=>cmd(label,'light '+v+' 10')).join('')}</div>${cfg.rgbw?cmd('Weißkanal testen','lightw 0 0 0 255 10'):''}${cmd('Startanimation','boot strip')}</section>
 <section class="card"><div class="row between"><h2>${cfg.mode==='tower'?'Signalsäule':'RGB+CCT'}</h2><span class="state" id="analogState"></span></div>
 ${cfg.mode==='tower'?`<div class="preview">${towerDisplay()}<small>12–24 V DC</small></div>`:''}
 ${analogControls()}${cfg.mode==='tower'&&cfg.analog&&cfg.lamps.some(pin=>pin!==5)?cmd('Lichtfolge starten','boot tower'):''}</section></div>
 <div class="grid"><section class="card"><h2>Klemmenpegel</h2><small>${mapping(cfg)}</small><div class="bars">${labels.map((v,i)=>`<span id="term${i}">${v}<b>0</b></span>`).join('')}</div>${cmd('Gesamte Startanimation','boot')}</section>
 <section class="card"><h2>Taster (SW3)</h2><p id="presses"></p><small>Kurz drücken, ${actions[cfg.shortPress]}<br>Lang drücken, ${actions[cfg.longPress]} ab ${cfg.holdMs/1000} s</small></section></div></div>`,more);
}
function profileForm(){

 return `<form id="profileForm" class="grid">
 <section class="card"><h2>WLED (CN1)</h2>
 ${input('Profilname','name',cfg.name,'text','required maxlength="48"')}
 <div class="fields">
 ${select('Streifentyp','rgbw',['RGB','RGBW'],Number(cfg.rgbw))}
 ${select('Reihenfolge','grb',['RGB','GRB'],Number(cfg.grb))}
 ${number('Anzahl LEDs','pixels',cfg.pixels,1,300)}
 ${number('Helligkeit (%)','brightness',cfg.brightness,1,100)}</div>
 ${colorInput('Arbeitslicht','work',cfg.work,cfg.workWhite)}
 <small id="model"></small>
 <small>Die Firmware begrenzt die Helligkeit auf einen geschätzten Verbrauch von ${state.budget} mA.</small></section>
 <section class="card"><h2>Analogausgang (CN2)</h2>
 <label>Angeschlossenes Gerät<select id="mode"><option value="tower">Signalsäule</option><option value="rgbcct">RGB+CCT-Streifen</option></select></label>
 ${flag('Ausgang aktiv','analog',cfg.analog)}
 <div class="stack" id="towerMap">
 <div class="fields">${towerRoles.map((name,i)=>select(name,'lamp'+i,terminals,towerPins(cfg)[i])).join('')}</div>
 <div id="sound" class="fields">${number('Ton (ms)','beepMs',cfg.beepMs,30,500)}${number('Pause (ms)','gapMs',cfg.gapMs,30,1000)}</div></div>
 <div class="stack" id="rgbMap">
 ${labels.map((v,i)=>`<div class="fields">${select('Klemme für '+v,'channel'+i,terminals,cfg.channels[i])}${number('Szene (0–255)','scene'+i,cfg.scene[i],0,255)}</div>`).join('')}</div>
 <small>Jede Klemme ist pro Gerät einmal verfügbar. Bei einer belegten Klemme tauschen die beiden Funktionen ihre Plätze.</small>
 <p class="note" id="pinSummary" aria-live="polite"></p></section>
 <section class="card"><h2>Taster (SW3)</h2>${select('Kurz drücken','shortPress',actions.slice(0,5),cfg.shortPress)}${select('Lang drücken','longPress',actions,cfg.longPress)}${number('Haltezeit (ms)','holdMs',cfg.holdMs,500,8000)}<small>10 Sekunden halten öffnet die WLAN-Einrichtung.</small></section>
 <section class="card"><h2>Startanimationen</h2>${colorInput('Farbe des Lauflichts','comet',cfg.comet,cfg.cometWhite)}${number('Lauflicht (ms)','stripMs',cfg.stripMs,0,10000)}
 <div id="towerStep">${number('Dauer je Signalstufe (ms)','stepMs',cfg.stepMs,0,3000)}</div><small>0 deaktiviert die jeweilige Animation. Beim Start sind nur Lichtkanäle aktiv.</small></section>
 <div class="row wide"><button class="primary">Profil speichern</button>${button('Zurücksetzen','profile-reset','danger')}</div></form>
 <br><section class="card"><h2>Profil übertragen</h2><p>Der Download enthält das gespeicherte Lichtprofil ohne Zugangsdaten.</p>
 <div class="row">${button('JSON herunterladen','export')}<input class="grow" id="import" type="file" accept=".json" aria-label="Profil auswählen"></div><div id="preview" class="stack" hidden></div></section>`;
}
function readProfile(){
 const s={...cfg,name:$('name').value.trim(),work:rgb($('work').value),comet:rgb($('comet').value),
   rgbw:hasWhite(),workWhite:hasWhite()?Number($('work').dataset.white):0,
   cometWhite:hasWhite()?Number($('comet').dataset.white):0,
   grb:Boolean(+$('grb').value),analog:$('analog').checked};
 for(const k of ['pixels','brightness','holdMs','shortPress','longPress','stripMs','stepMs','beepMs','gapMs'])if(!$(k).disabled)s[k]=+$(k).value;
 s.mode=$('mode').value;
 s.lamps=s.lamps.map((v,i)=>+$('lamp'+i).value);
 s.buzzerPin=+$('lamp3').value;
 s.channels=labels.map((v,i)=>+$('channel'+i).value);
 s.scene=labels.map((v,i)=>$('scene'+i).disabled?cfg.scene[i]:+$('scene'+i).value);
 return s;
}
function wireProfile(){
 const mode=$('mode');
 mode.value=cfg.mode;
 function updateFormat(){
    const white=hasWhite();
    $('grb').options[0].textContent=white?'RGBW':'RGB';
    $('grb').options[1].textContent=white?'GRBW':'GRB';
    $('model').textContent=white?'Für SK6812 RGBW mit separatem Weißkanal.':'Für WS2812B mit drei Farbkanälen.';
    for(const id of ['work','comet']){
       const btn=$(id);
       if(!white && rgb(btn.value)===0)btn.value='#ffffff';
       paintButton(btn);
    }
 }
 $('rgbw').onchange=updateFormat;
 updateFormat();
 function show(){
    const tower=mode.value==='tower';
    $('towerMap').hidden=$('towerStep').hidden=!tower;
    $('rgbMap').hidden=tower;
    $('sound').hidden=$('lamp3').value==='5';
    for(const id of ['beepMs','gapMs'])$(id).disabled=!tower || $('sound').hidden;
    $('stepMs').disabled=!tower;
    for(let i=0;i<5;i++) $('scene'+i).disabled=tower || $('channel'+i).value==='5';
    const pins=tower?towerRoles.map((_,i)=>+$('lamp'+i).value):labels.map((_,i)=>+$('channel'+i).value);
    const free=labels.filter((_,i)=>!pins.includes(i));
    $('pinSummary').textContent=free.length?free.join(', ')+' frei':'Alle fünf Klemmen belegt';
 }
 for(const group of ['towerMap','rgbMap']){
    const fields=[...$(group).querySelectorAll('select')];
    for(const field of fields){
       field.dataset.last=field.value;
       field.onchange=()=>{
          const other=fields.find(v=>v!==field && v.value===field.value);
          if(other && field.value!=='5'){
             other.value=other.dataset.last=field.dataset.last;
          }
          field.dataset.last=field.value;
          show();
       };
    }
 }
 mode.onchange=show;
 show();
}
async function saveProfile(s){
 const changed=cfg.mode!==s.mode || !cfg.analog || mapping(s)!==mapping(cfg);
 if(changed && s.analog && !await ask(deviceName(s)+' aktivieren?',mapping(s)+'\n\nPrüfe die Verkabelung. Beim Speichern werden die Ausgänge ausgeschaltet. Ändere die Verdrahtung nur im stromlosen Zustand.','Profil speichern',{symbol:'profile'}))return;
 await api('profile-save',s);
 await route();
 toast('Profil gespeichert');
}
const eventNames={
 prepare:'Vorbereitung',print:'Druck läuft',pause:'Pause',attention:'Eingriff erforderlich',
 error:'Fehler',cancel:'Abbruch',finish:'Druck erfolgreich',open:'Tür geöffnet',close:'Tür geschlossen'
};
const effects=['Ignorieren','Aus','Dauerlicht','Blinken'];
const eventKeys=Object.keys(eventNames);
function eventsForm(){
 return `<form class="stack" id="eventsForm">
 <section class="card">
   <div class="row between">${flag('Automatische Lichtsteuerung','eventsEnabled',cfg.events.enabled)}
   <a href="#printer">Drucker einrichten</a></div>
   ${select('Ereignis','eventChoice',Object.values(eventNames),0)}
   <small id="prepareHint">Die Vorbereitung dauert vom Auftragsstart bis zur ersten gemeldeten Schicht. Dazu gehören das Aufheizen von Bett und Düse, die Düsenreinigung, das Homing und die Bettnivellierung.</small>
   <small>Fehler und Eingriffe haben Vorrang vor der Tür, die Tür vor der Druckphase. „Ignorieren“ lässt die nächste Regel zu. „Aus“ schaltet den Ausgang ab.</small>
 </section>
 <div id="eventFields" class="grid"></div>
 <div class="row"><button class="primary">Alle Regeln speichern</button></div>
 <p class="note">Zum Schutz des Scans bleibt WLED während der ersten Schicht und ihrer Prüfung aus. Das gilt auch bei geöffneter Tür, manuellen Tests und ausgeschalteter Automatik. Bei aktivem Druckerempfang wartet WLED auf einen aktuellen Status.</p>
 </form>`;
}
function wireEvents(){
 const draft=JSON.parse(JSON.stringify(cfg.events));
 const choice=$('eventChoice'), form=$('eventsForm'), tower=cfg.mode==='tower';
 let current=0;
 function render(){
    const key=eventKeys[current], rule=draft[key], s=rule.strip, a=rule.analog;
    $('prepareHint').hidden=key!=='prepare';
    const min=['finish','cancel','close'].includes(key)?1:0;
    const timing=(id,ms,seconds)=>`
      <div id="${id}Blink">${number('Ein- und Auszeit (ms)',id+'Ms',ms,150,5000)}</div>
      <div id="${id}Time" class="stack">${number('Dauer (s)',id+'Sec',seconds,min,3600)}
      ${min?'':'<small>0 gilt für die gesamte Phase.</small>'}</div>`;
    const buzzer=tower && ['attention','error'].includes(key);
    $('eventFields').innerHTML=`
    <section class="card"><h2>WLED</h2>
      ${select('Licht','stripEffect',effects,s[0])}
      <div id="stripStyle" class="stack">${colorInput('Farbe','eventColor',s[1],s[2])}
      ${number('Helligkeit (%)','eventBrightness',s[3],1,100)}</div>
      ${timing('strip',s[4],s[5])}
    </section>
    <section class="card"><h2>${deviceName(cfg)}</h2>
      ${cfg.analog?'':'<small>Der Analogausgang ist im Lichtprofil deaktiviert.</small>'}
      ${select('Licht','analogEffect',effects,a[0])}
      <div id="analogStyle" class="stack">${tower?
        select('Leuchte','eventLamp',cfg.lamps.map((pin,i)=>towerRoles[i]+' ('+terminals[pin]+')'),a[1]):
        '<div class="fields">'+labels.map((v,i)=>number(v+' (0–255)','eventLevel'+i,a[2+i],0,255)).join('')+'</div>'}</div>
      ${timing('analog',a[7],a[8])}
      ${buzzer?flag('Einmal kurz summen','eventBeep',rule.beep)+'<small>Summer auf '+terminals[cfg.buzzerPin]+' ('+cfg.beepMs+' ms)</small>':''}
      <a href="#profile">Lichtprofil und Belegung</a>
    </section>`;
    paintButton($('eventColor'));
    for(const id of ['strip','analog']){
       const effect=$(id+'Effect');
       effect.onchange=()=>{
          for(const [suffix,visible] of [['Style',+effect.value>=2],['Blink',+effect.value===3],['Time',+effect.value>0]]){
             const area=$(id+suffix);
             area.hidden=!visible;
             area.querySelectorAll('input,select').forEach(el=>{
                el.disabled=!visible;
                if(!visible && el.tagName==='INPUT' && !el.value)el.value=el.defaultValue;
             });
          }
       };
       effect.onchange();
    }
 }
 function collect(){
    const rule=draft[eventKeys[current]],s=rule.strip,a=rule.analog;
    for(const [id,arr,pos] of [['strip',s,4],['analog',a,7]]){
       arr[0]=+$(id+'Effect').value;
       if(arr[0]===3)arr[pos]=+$(id+'Ms').value;
       if(arr[0])arr[pos+1]=+$(id+'Sec').value;
    }
    if(s[0]>=2){
       s[1]=rgb($('eventColor').value);
       s[2]=cfg.rgbw?Number($('eventColor').dataset.white):0;
       s[3]=+$('eventBrightness').value;
    }
    if(a[0]>=2){
       if(tower)a[1]=+$('eventLamp').value;
       else labels.forEach((v,i)=>a[2+i]=+$('eventLevel'+i).value);
    }
    if($('eventBeep'))rule.beep=$('eventBeep').checked;
    draft.enabled=$('eventsEnabled').checked;
    return draft;
 }
 choice.onchange=()=>{
    if(!form.reportValidity()){choice.value=current;return}
    collect();
    current=+choice.value;
    render();
 };
 form.readEvents=collect;
 render();
}
function printerPanel(info=false){
 return `<section class="card">
   <div class="row between"><h2>${info?'Drucker':'Live-Status'}</h2>${info?'<a href="#printer">Einrichten</a>':''}</div>
   <p id="printerLink" role="status"></p><dl id="printerReadings"></dl>
   ${info?'':'<a href="#events">Ereignisse einrichten</a>'}
 </section>`;
}
function printerForm(){
 const p=state.printer||{};
 return `<div class="grid">
 <form class="card" id="printerForm">
   <h2>Bambu Lab X1 Carbon</h2>
   <p>PandaLED liest den Status direkt im Heimnetz. Der Cloud-Betrieb bleibt aktiv.</p>
   ${input('IP-Adresse des Druckers','printerIp',p.ip,'text','required inputmode="decimal" maxlength="15" placeholder="192.168.10.42"')}
   ${input('Seriennummer des Druckers','printerSerial',p.serial,'text','required minlength="8" maxlength="32" autocomplete="off" autocapitalize="characters" spellcheck="false"')}
   ${input('LAN-Zugangscode','printerCode','','password','minlength="8" maxlength="8" autocomplete="new-password" '+(p.ip?'placeholder="Gespeichert"':'required'))}
   <small>IP-Adresse und Zugangscode findest du in den Netzwerkeinstellungen des X1C. Verwende die WebUI nur in einem vertrauenswürdigen WLAN.</small>
   ${flag('Status empfangen','printerEnabled',!p.ip||p.enabled)}
   <button class="primary" id="printerSave">Speichern und verbinden</button>
   ${p.ip?button('Drucker entfernen','printer-remove','danger'):''}
 </form>${printerPanel()}</div>`;
}
function wirePrinter(){
 const serial=$('printerSerial'), code=$('printerCode'), enabled=$('printerEnabled');
 const change=()=>{
    code.required=!state.printer?.serial || serial.value.trim().toUpperCase()!==state.printer.serial;
    code.placeholder=code.required?'Acht Zeichen':'Gespeichert';
    $('printerSave').textContent=enabled.checked?'Speichern und verbinden':'Deaktiviert speichern';
 };
 serial.oninput=enabled.onchange=change;
 change();
}
function refreshPrinter(){
 const p=state.printer||{};
 const age=p.age==null?'Noch keine':p.age===0?'Gerade eben':'Vor '+p.age+' s';
 const phase=p.stale?'Daten veraltet':p.phase||(p.subscribed?'Warte auf Statusmeldung':'Unbekannt');
 const link=(p.link||'Noch nicht eingerichtet')+(p.retry?' (neuer Versuch in '+p.retry+' s)':'');
 const progress=p.percent==null?'':' ('+p.percent+' %)';
 const el=$('printerSummary')||$('printerLink');
 if(!el)return;
 if(el.textContent!==link)el.textContent=link;
 el.classList.toggle('good',!!p.subscribed&&!p.stale);
 const detail={};
 if(p.ip){
    if(page==='info')Object.assign(detail,{Modell:'Bambu Lab X1 Carbon','IP-Adresse':p.ip,Seriennummer:p.serial});
    detail.Druckstatus=phase+progress;
    if(p.layer!=null)detail.Schicht=p.layers?p.layer+' von '+p.layers:p.layer;
    if(p.minutes!=null)detail.Restzeit=(p.minutes>=60?Math.floor(p.minutes/60)+' h ':'')+p.minutes%60+' min';
    detail.Tür=p.open==null?'Unbekannt':p.open?'Offen':'Geschlossen';
    detail['Letzte Meldung']=age;
    if(p.error)detail.Fehlercode=p.error;
    if(page==='printer'){
       detail.Statusabo=p.subscribed?'Bestätigt':'Inaktiv';
       detail.Meldungen=p.reports||0;
       if(p.rejected)detail.Verworfen=p.rejected;
       if(p.stage!=null)detail.Phasennummer=p.stage;
    }
 }
 if(page==='home'){
    $('printerName').textContent=p.ip?'Bambu Lab X1 Carbon':'Drucker';
    const metrics=$('printerMetrics');
    metrics.hidden=!p.ip;
    metrics.innerHTML=rows(detail);
    const bar=$('printProgress');
    bar.hidden=p.percent==null||p.stale||!p.subscribed;
    if(!bar.hidden)bar.value=p.percent;
 }else $('printerReadings').innerHTML=rows(detail);
}
function info(){
 const reason=['Unbekannt','Einschalten','Extern','Software','Panik','Interrupt-Watchdog','Task-Watchdog','Watchdog','Tiefschlaf','Unterspannung'][state.reset]||state.reset;
 return `<div class="grid">
 <div class="stack"><section class="card"><h2>Gerät</h2>
 <dl id="runtime">
 ${rows({Board:'PandaLED',Hardware:'HW rev '+state.revision,Seriennummer:state.serial||'Nicht hinterlegt',
    Firmware:state.version,'ESP-IDF':state.idf,Flash:state.flash/1048576+' MiB',Neustartgrund:reason})}
 <div><dt>Freier RAM</dt><dd id="freeRam"></dd></div>
 <div><dt>Laufzeit</dt><dd id="uptime"></dd></div>
 </dl></section>${printerPanel(true)}</div>
 <div class="stack"><section class="card"><h2>Netzwerk</h2>
 <dl><div><dt>WLAN-Name</dt><dd id="networkName"></dd></div>
 <div><dt>Hostname</dt><dd id="hostname"></dd></div>
 <div><dt>Signalstärke</dt><dd id="signal"></dd></div>
 <div><dt>IP-Adresse</dt><dd id="ipAddress"></dd></div>
 <div><dt>MAC-Adresse</dt><dd>${esc(state.mac)}</dd></div></dl></section>
 <section class="card"><h2>Seriennummer prüfen</h2>
 ${input('Board-Seriennummer','sn',state.serial,'text','maxlength="32"')}
 ${button('Prüfen','sn','primary')}</section></div></div>`;
}
function content(name){
 switch(name){
 case 'home':return overview();
 case 'test':return testPage();
 case 'settings':return settingsMenu();
 case 'printer':return section(name,printerForm());
 case 'events':return section(name,eventsForm());
 case 'profile':return section(name,profileForm());
 case 'backup':return section(name,backupForms(false));
 case 'info':return section(name,info());
 case 'logs':return section(name,`<div class="card"><div class="row between">${flag('Nur Warnungen','warnings',false)}${button('Protokoll herunterladen','download')}</div><div id="entries"></div><small>Die letzten 48 Einträge seit dem Start. Zeiten zeigen die Laufzeit des Boards.</small></div>`);
 case 'wifi':return section(name,`<section class="card narrow"><h2>WLAN wechseln</h2><p>Die Einrichtung startet das Board neu. Das bisherige Netzwerk bleibt bis zur Bestätigung gespeichert.</p>${button('Setup-Zugang anzeigen','ap-key')}<div id="key" class="stack" hidden></div></section>`);
 case 'security':return section(name,`<form class="card narrow" id="password">${admin()}<button class="primary">Passwort ändern</button></form>`);
 case 'device':return section(name,`<section class="card narrow"><h2>Zurücksetzen</h2><p>Ein WLAN-Reset entfernt WLAN und Admin-Zugang. Der Werksreset löscht zusätzlich das Lichtprofil und den Druckerzugang und erzeugt einen neuen Setup-Schlüssel, der über USB ausgegeben wird.</p><div class="row">${button('WLAN zurücksetzen','wifi-reset','danger')}${button('Werkseinstellungen','reset','danger')}</div></section>`);
 case 'update':return section(name,`<form class="card narrow" id="update"><span class="icon">${icon('update')}</span><h2>PandaLED V1.5 (${esc(state.version)})</h2><p>Wähle die signierte <code>firmware.bin</code> für PandaLED V1.5. Sie unterstützt Signalsäule und RGB+CCT. Das Update enthält die WebUI. Dein Profil bleibt erhalten.</p><label>Firmware-Datei<input id="file" required type="file" accept=".bin"></label><p class="note">Die Ausgänge werden ausgeschaltet. Lass die Stromversorgung bis zum Neustart angeschlossen.</p><progress id="progress" value="0" max="100" hidden></progress><small id="uploadState"></small><button class="primary">Update installieren</button></form>`);
 default:return overview();
 }
}
function refresh(){
 refreshPrinter();
 if($('stripState')){
    const on=state.on||state.boot;
    const c=state.boot?cfg.comet:state.color;
    const white=state.boot?cfg.cometWhite:state.white;
    $('stripState').textContent=['','Warte auf Drucker','Schicht 1 geschützt','Scan aktiv'][state.stripLock] || (state.boot?'Startanimation':on?state.brightness+' %':'Aus');
    $('stripState').classList.toggle('good',on);
    $('diodes').style.setProperty('--led',on?displayColor(c,white):'var(--line)');
    $('diodes').classList.toggle('lit',on);
    const active=cfg.analog && (state.towerBoot||state.buzzing||state.levels.some(x=>x));
    $('analogState').textContent=!cfg.analog?'Deaktiviert':active?'Aktiv':'Aus';
    $('analogState').classList.toggle('good',active);
    cfg.lamps.forEach((v,i)=>$('lamp'+i)?.classList.toggle('on',!!state.levels[v]));
    if(page==='home')refreshOverview(on,c,white);
    if($('presses')){
        $('presses').textContent=(state.down?'Gedrückt':'Losgelassen')+' ('+state.presses+' Aktionen seit Start)';
        $('remaining').textContent=state.remaining?'Noch '+Math.ceil(state.remaining/1000)+' s':'Kein Test aktiv';
        state.levels.forEach((v,i)=>{const t=$('term'+i); t.classList.toggle('active',!!v);t.querySelector('b').textContent=v});
    }
 }
 if($('runtime')){
    $('freeRam').textContent=Math.floor(state.heap/1024)+' KiB';
    $('uptime').textContent=duration(state.uptime);
    $('networkName').textContent=state.ssid||'Nicht verbunden';
    $('hostname').textContent=state.host?state.host+'.local':'Nicht verfügbar';
    $('signal').textContent=state.ip && state.rssi<0?state.rssi+' dBm':'Nicht verbunden';
    $('ipAddress').textContent=state.ip||'Nicht verbunden';
 }
}
function paintLogs(){
 if(!$('entries'))return;
 $('entries').innerHTML=logs.filter(l=>!$('warnings').checked||l.warning).reverse().map(l=>`<div class="log ${l.warning?'warn':''}"><time>${duration(l.time)}</time><span>${esc(l.text)}</span></div>`).join('')||'<p>Keine Einträge</p>';
}
async function tick(){
 clearTimeout(timer);
 if(!signedIn || !['logs','home','info','test','printer'].includes(page))return;
 try {
    if(!busy && !document.hidden){
       if(page==='logs'){logs=await api('logs');paintLogs()}
       else {state=await api('status');refresh()}
    }
 }catch(e){if(signedIn)toast('Verbindung unterbrochen. Versuche es erneut …',true)}
 if(signedIn)timer=setTimeout(tick,page==='test'?400:2000);
}
function pageName(){
 const key=location.hash.slice(1);
 return Object.hasOwn(nav,key)||Object.hasOwn(pages,key)?key:'home';
}
async function route(snapshot){
 if(!signedIn || pending)return;
 const hash=location.hash;
 const name=pageName();
 clearTimeout(timer);
 $('nav').setAttribute('aria-busy','true');
 try{
    const data=snapshot||await api('hello',{dashboard:true});
    if(location.hash!==hash)return;
    if(!data.signedIn){signedIn=false;login();return}
    if(!data.status||!data.profile)throw Error('Gerätedaten unvollständig. Bitte Seite neu laden.');
    state=data.status;
    cfg=data.profile;
 }finally{$('nav').removeAttribute('aria-busy')}
 replacePage(name,content(name));
 app.querySelectorAll("[data-picker]").forEach(paintButton);
 refresh();
 if($('brightness')?.type==='range'){
    const slider=$('brightness');
    slider.oninput=()=>{$('level').textContent=slider.value+' %'};
    slider.oninput();
 }
 if($('warnings'))$('warnings').onchange=paintLogs;
 if($('import')){wireProfile();$('import').onchange=()=>guard(preview)}
 if(name==='backup')wireBackup(false);
 if(name==='printer')wirePrinter();
 if(name==='events')wireEvents();
 tick();
}
function download(name,data,type='application/json'){
 const a=document.createElement('a');
 a.href=URL.createObjectURL(new Blob([data],{type}));a.download=name;a.click();
 setTimeout(()=>URL.revokeObjectURL(a.href),2000);
}
async function preview(){
 $('preview').hidden=true;
 const file=$('import').files[0];
 if(!file || file.size>8192)throw Error('Bitte eine JSON-Datei bis 8 KiB auswählen.');
 imported=await api('check',JSON.parse(await file.text()));
 $('preview').innerHTML=`<h3>Import prüfen</h3>${list({Profil:imported.name,LEDs:imported.pixels,Arbeitslicht:hex(imported.work)+(imported.rgbw?', W '+imported.workWhite:'')+' bei '+imported.brightness+' %',WLED:stripType(imported),Gerät:deviceName(imported),Klemmen:mapping(imported),Ausgang:imported.analog?'Aktiv':'Aus',Taster:actions[imported.shortPress]+' / '+actions[imported.longPress]})}${button('Import bestätigen','apply','primary')}`;
 $('preview').hidden=false;
}
let routeQueued=false;
async function guard(fn){
 if(busy){
    if(fn===route)routeQueued=true;
    return;
 }
 busy=true;
 try{
    do{
       routeQueued=false;
       try{await fn()}catch(e){
          if(!page)throw e;
          toast(e.message,true);
       }
       // Hash changes during a request collapse into one visit to the latest URL.
       fn=route;
    }while(routeQueued && signedIn && !pending);
 }finally{busy=false}
}
async function ota(){
 const file=$('file').files[0];
 if(!file||file.size<8192||file.size>0x2f0000||file.size%4096)throw Error('Signierte firmware.bin auswählen.');
 if(!await ask('Firmware installieren?',file.name+'\n\nDie Ausgänge schalten ab und PandaLED startet neu. Lass die Stromversorgung angeschlossen.','Installieren',{symbol:'update'}))return;
 pending=true;
 $('progress').hidden=false;
 $('update').querySelector('button').disabled=true;
 return new Promise((resolve,reject)=>{
    const x=new XMLHttpRequest();
    x.open('POST','/api/ota');
    x.setRequestHeader('X-Panda','LED');
    x.upload.onprogress=e=>{
       $('progress').value=e.loaded/file.size*100;
       $('uploadState').textContent=e.loaded===file.size?'Signatur und Image werden geprüft …':Math.round($('progress').value)+' % übertragen';
    };
    const error=message=>{pending=false;$('update').querySelector('button').disabled=false;$('uploadState').textContent=message;reject(Error(message))};
    x.onerror=()=>error('Verbindung zum Gerät verloren. Versionsstand prüfen.');
    x.onload=()=>{
       if(x.status===401){pending=false;signedIn=false;login();reject(Error('Bitte erneut anmelden.'));return}
       if(x.status!==200){let msg;try{msg=JSON.parse(x.responseText).error}catch{}error(msg||'Update fehlgeschlagen');return}
       pending=false;
       restarting('Firmware übertragen und geprüft. Die WebUI verbindet sich gleich erneut.',true);
       resolve();
    };
    x.send(file);
 });
}

async function sendCommand(command){
 if(state.stripLock && /^(light|boot$|boot strip|toggle)/.test(command))
    throw Error('WLED ist gesperrt. Bitte warte auf einen aktuellen Druckerstatus und das Ende der Prüfung.');
 await api('command',{command,test:page==='test'});
 state=await api('status');refresh();
}
async function action(key){
 switch(key){
 case 'reload':location.reload();return;
 case 'light':{
    const c=rgb($('color').value);
    const args=[c>>16,c>>8&255,c&255];
    if(cfg.rgbw)args.push(Number($('color').dataset.white));
    return sendCommand([cfg.rgbw?'lightw':'light',...args,$('brightness').value].join(' '));
 }
 case 'pwm':return sendCommand('pwm '+labels.map((v,i)=>$('pwm'+i)?.value||'0').join(' '));
 case 'printer-remove':
   if(!await ask('Drucker entfernen?','Die Verbindung wird getrennt und der gespeicherte LAN-Zugangscode gelöscht.','Entfernen',{symbol:'printer',danger:true}))return;
   await api('printer-remove',{confirm:true});
   await route();toast('Drucker entfernt');return;
 case 'scan':return scan();
 case 'setup-start':setupStart();return;
 case 'setup-new':setupUI();return;
 case 'setup-restore':replacePage('restore',backupForms(true));wireBackup(true);return;
 case 'logout':await api('logout');signedIn=false;login();return;
 case 'export':download('PandaLED.json',JSON.stringify(cfg,null,2));return;
 case 'download':download('PandaLED.log',logs.map(l=>duration(l.time)+' '+(l.warning?'WARN ':'')+l.text).join('\n'),'text/plain');return;
 case 'apply':return saveProfile(imported);
 case 'sn':{
   const sn=$('sn').value.trim();
   if(!sn)throw Error('Bitte eine Seriennummer eingeben.');
   window.open('https://cdn.code7.io/pcb/pl.php?q='+encodeURIComponent(sn),'_blank','noopener,noreferrer');return;
 }
 case 'profile-reset':
   if(!await ask('Lichtprofil zurücksetzen?','Deine Einstellungen werden durch das Standardprofil ersetzt. Für die Signalsäule gilt dann Rot an R, Gelb an B, Grün an G und Summer an WW.','Zurücksetzen',{symbol:'profile',danger:true}))return;
   await api(key);await route();toast('Profil zurückgesetzt');
   return;
 case 'ap-key':{
   const data=await api(key);
   $('key').innerHTML=`<p>Notiere dir diese Zugangsdaten vor dem Neustart.</p>${list({'Setup-WLAN':state.ap,'Schlüssel':data.key})}${button('Einrichtung starten','setup','primary')}`;
   $('key').hidden=false;return;
 }
 case 'restart':case 'setup':
   if(!await ask(key==='restart'?'PandaLED neu starten?':'WLAN-Einrichtung starten?','Die Ausgänge schalten ab und die Startanimation läuft erneut.'+(key==='setup'?' Verbinde dich danach mit '+state.ap+'.':''),'Neu starten',{symbol:'restart'}))return;
   await api(key);restarting(key==='restart'?'Die WebUI verbindet sich gleich erneut.':'Mit '+esc(state.ap)+' verbinden und http://192.168.4.1/ öffnen.',key==='restart');return;
 case 'wifi-reset':case 'reset':
   if(!await ask(key==='reset'?'Werkseinstellungen wiederherstellen?':'WLAN zurücksetzen?',
      key==='reset'?'Alle Einstellungen und Zugänge werden gelöscht. Den neuen Setup-Schlüssel erhältst du über USB.':'WLAN und Admin-Zugang werden gelöscht. Lichtprofil und Drucker bleiben gespeichert.',
      'Zurücksetzen',{symbol:key==='reset'?'device':'wifi',danger:true,reset:true}))return;
   await api(key,{confirm:'RESET'});restarting('Verbinde dich mit dem Setup-WLAN. Der Schlüssel steht im USB-Monitor.');return;
 }
}
app.addEventListener('click',e=>{
 const b=e.target.closest('button');
 if(!b)return;
 if(b.dataset.picker)colorDialog(b);
 if(b.dataset.command)guard(()=>sendCommand(b.dataset.command));
 if(b.dataset.action)guard(()=>action(b.dataset.action));
});
app.addEventListener('submit',e=>{
 e.preventDefault();
 guard(async()=>{
    const id=e.target.id;
    if(id==='login'){
        await progress(e.target.querySelector('.primary'),'Anmeldung läuft …',async()=>{
            await api('login',{admin:$('admin').value});
            $('admin').value='';
            const data=await api('hello',{dashboard:true});
            signedIn=data.signedIn;
            if(!signedIn)throw Error('Erlaube Cookies für PandaLED, damit du angemeldet bleibst.');
            await route(data);
        });
    }else if(id==='printerForm'){
        const data={ip:$('printerIp').value.trim(),serial:$('printerSerial').value.trim().toUpperCase(),
           code:$('printerCode').value,enabled:$('printerEnabled').checked};
        await progress($('printerSave'),'Wird gespeichert …',()=>api('printer',data));
        $('printerCode').value='';
        await route();
        if(data.enabled)$('printerLink')?.scrollIntoView({block:'center'});
        else toast('Druckerverbindung deaktiviert');
    }else if(id==='backupForm'){
        await exportBackup();
    }else if(id==='trial'){
        await trial();
    }else if(id==='finish'||id==='password'){
        const pass=$('admin').value;
        if([...pass].length<4 || new TextEncoder().encode(pass).length>96)
            throw Error('Wähle mindestens vier Zeichen und höchstens 96 Byte.');
        if(pass!==$('repeat').value)throw Error('Passwörter stimmen nicht überein.');
        if(id==='finish'){
            await progress(e.target.querySelector('.primary'),'Einstellungen werden gespeichert …',()=>api('save',{...credentials(),admin:pass}));
            restarting(`Wechsle ins WLAN ${esc(portal.ssid)} und öffne ${boardLinks(portal)}.`);
        }else{
            await progress(e.target.querySelector('.primary'),'Passwort wird gespeichert …',()=>api('password',{admin:pass}));
            signedIn=false;login();toast('Bitte erneut anmelden.');
        }
    }else if(id==='eventsForm'){
        await progress(e.target.querySelector('.primary'),'Regeln werden gespeichert …',()=>saveProfile({...cfg,events:e.target.readEvents()}));
    }else if(id==='profileForm'){
        await progress(e.target.querySelector('.primary'),'Profil wird gespeichert …',()=>saveProfile(readProfile()));
    }else if(id==='update')await ota();
 });
});
window.addEventListener('hashchange',()=>{$('decision')?.close();guard(route)});
window.addEventListener('beforeunload',e=>{if(pending){e.preventDefault();e.returnValue=''}});
async function start(){
 try{
   const request=api('hello',{dashboard:true});
   const name=pageName();
   const cards=name==='home'?['Drucker','WLED','Analogausgang']:[];
   app.innerHTML=section(name,`<div class="grid" aria-hidden="true">${cards.map((label,i)=>`<div class="card loadingCard ${i===0?'wide':''}"><h2>${label}</h2></div>`).join('')}</div>`,
      '<small role="status" class="working">Verbinde …</small>');
   const data=await request;
   if(data.setup){portal=data;signedIn=false;setupStart()}
   else if(data.signedIn){signedIn=true;await guard(()=>route(data))}
   else {signedIn=false;login()}
 }catch(e){replacePage('retry',`<div class="card narrow"><h2>Gerät nicht erreichbar</h2>${button('Erneut versuchen','reload')}</div>`)}
}
start();
