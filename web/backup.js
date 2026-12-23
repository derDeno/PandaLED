'use strict';

// The ESP32 serves the UI over HTTP, including in an offline setup network.
// Keep the file password in this browser. V1 fixes all algorithms and costs.
const backupFile = (() => {
 const utf8=new TextEncoder();
 const format='PandaLED-Backup';
 const aad=utf8.encode('PandaLED-Backup/v1/PBKDF2-SHA256/600000/AES-256-GCM');
 const base64=bytes=>btoa(String.fromCharCode(...bytes));
 const bytes=value=>Uint8Array.from(atob(value),c=>c.charCodeAt(0));
 async function crypt(input,password,salt,iv,encrypt){
    if(!password || salt.length!==16 || iv.length!==12)throw Error('Ungültige Verschlüsselungsdaten.');
    const key=await backupCrypto.pbkdf2Async(backupCrypto.sha256,utf8.encode(password),salt,{c:600000,dkLen:32});
    try{
       const cipher=backupCrypto.gcm(key,iv,aad);
       return encrypt?cipher.encrypt(input):cipher.decrypt(input);
    }finally{key.fill(0)}
 }
 async function create(data,password){
    const file={format,version:1,encrypted:!!password};
    if(!password)return {...file,data};
    const salt=crypto.getRandomValues(new Uint8Array(16));
    const iv=crypto.getRandomValues(new Uint8Array(12));
    const sealed=await crypt(utf8.encode(JSON.stringify(data)),password,salt,iv,true);
    return {...file,salt:base64(salt),iv:base64(iv),data:base64(sealed)};
 }
 function parse(text){
    let file;
    try{file=JSON.parse(text)}catch{throw Error('Die Datei enthält kein gültiges JSON.')}
    if(file?.format!==format || file.version!==1 || typeof file.encrypted!=='boolean' ||
       Object.keys(file).length!==(file.encrypted?6:4) ||
       (file.encrypted ? ![file.salt,file.iv,file.data].every(v=>typeof v==='string' && v.length)
                       : !file.data || typeof file.data!=='object' || Array.isArray(file.data)))
       throw Error('Bitte eine vollständige PandaLED-Sicherung auswählen. Einzelne Lichtprofile lassen sich im Lichtprofil importieren.');
    return file;
 }
 async function open(file,password){
    if(!file.encrypted)return file.data;
    try{
       const plain=await crypt(bytes(file.data),password,bytes(file.salt),bytes(file.iv),false);
       return JSON.parse(new TextDecoder('utf-8',{fatal:true}).decode(plain));
    }catch{throw Error('Falsches Sicherungspasswort oder beschädigte Datei.')}
 }
 return {create,parse,open};
})();

function setupStart(){
 replacePage('welcome',`<section class="card narrow">
 <span class="icon">${icon('settings')}</span><h1>PandaLED einrichten</h1>
 <p>Richte dein WLAN und den Admin-Zugang ein oder übernimm alle Einstellungen aus einer Sicherung.</p>
 ${button('Neu einrichten','setup-new','primary')}
 ${button('Wiederherstellen','setup-restore')}
 ${portal.temporary?'<small>Ohne Speichern wechselt das Board nach zehn Minuten zurück ins bisherige WLAN.</small>':''}
 </section>`);
}

function backupForms(setup){
 const restore=`<form class="card" id="restoreForm">
 <span class="icon">${icon('backup')}</span><h2>Wiederherstellen</h2>
 <p>Wähle die JSON-Sicherung aus. Du kannst die Einstellungen vor dem Übernehmen prüfen.</p>
 <label>Sicherungsdatei<input type="file" id="backupFile" accept=".json,application/json" required></label>
 <div hidden id="unlock">${input('Sicherungspasswort','unlockPass','','password','disabled autocomplete="off"')}</div>
 <button id="review" disabled>Datei prüfen</button>
 <small role="status" id="restoreStatus"></small><div class="stack" id="reviewData" hidden></div>
 ${setup?`<small>Falls sich die Dateiauswahl hier nicht öffnet, rufe <a href="http://192.168.4.1/">192.168.4.1</a> im Browser auf.</small>${button('Zurück','setup-start')}`:''}</form>`;
 if(setup)return `<div class="narrow">${restore}</div>`;
 return `<div class="grid backup"><form class="card" id="backupForm">
 <span class="icon">${icon('download')}</span><h2>Sicherung erstellen</h2>
 <p>Die Datei enthält dein Lichtprofil, den Admin-Zugang sowie die Zugangsdaten für WLAN und Drucker.</p>
 ${input('Aktuelles Admin-Passwort','verifyAdmin','','password','required autocomplete="current-password"')}
 ${flag('Datei mit Passwort verschlüsseln','protect',true)}
 <div id="protection" class="stack">
 ${input('Sicherungspasswort','backupPass','','password','required minlength="4" autocomplete="new-password"')}
 ${input('Sicherungspasswort wiederholen','backupRepeat','','password','required autocomplete="new-password"')}
 <small>Wähle mindestens vier Zeichen. Ohne dieses Passwort lässt sich die Datei nicht wiederherstellen.</small></div>
 <p class="note warn" id="plainWarning" hidden>Die Datei enthält dein WLAN-Passwort und den gespeicherten LAN-Zugangscode im Klartext und den Prüfwert des Admin-Passworts. Bewahre sie vertraulich auf.</p>
 <button class="primary" id="saveBackup">JSON herunterladen</button><small role="status" id="saveStatus"></small></form>
 ${restore}<small class="wide">Die WebUI überträgt Einstellungen per HTTP. Verwende sie nur in einem vertrauenswürdigen Netzwerk. Für die Weitergabe ohne Zugangsdaten kannst du das <a href="#profile">Lichtprofil exportieren</a>.</small></div>`;
}

async function exportBackup(){
 const protect=$('protect').checked;
 const pass=protect?$('backupPass').value:'';
 if(protect && [...pass].length<4)throw Error('Wähle mindestens vier Zeichen.');
 if(protect && pass!==$('backupRepeat').value)throw Error('Die Sicherungspasswörter stimmen nicht überein.');
 if(!protect && !await ask('Ohne Passwort sichern?','WLAN-Passwort und LAN-Zugangscode sind in der JSON-Datei lesbar. Bewahre die Datei vertraulich auf.','Herunterladen',{symbol:'download'}))return;
 const status=$('saveStatus'), submit=$('saveBackup');
 submit.disabled=$('protect').disabled=true;
 status.classList.add('working');
 status.textContent='Zugang wird geprüft …';
 try{
    const data=await api('backup',{admin:$('verifyAdmin').value});
    if(!status.isConnected)return;
    $('verifyAdmin').value='';
    if(protect)status.textContent='Datei wird verschlüsselt …';
    const file=await backupFile.create(data,pass);
    if(!status.isConnected)return;
    download('PandaLED-Sicherung-'+new Date().toISOString().slice(0,10)+'.json',JSON.stringify(file,null,2));
    $('backupPass').value=$('backupRepeat').value='';
    status.textContent=protect?'Verschlüsselte Sicherung erstellt.':'Unverschlüsselte Sicherung erstellt.';
 }catch(e){status.textContent=e.message;throw e}
 finally{status.classList.remove('working');submit.disabled=false;if(status.isConnected)$('protect').disabled=false}
}

function wireBackup(setup){
 if(!setup){
    $('protect').onchange=()=>{
       const protect=$('protect').checked;
       $('protection').hidden=!protect;
       $('plainWarning').hidden=protect;
       for(const el of $('protection').querySelectorAll('input')){
          el.disabled=!protect;
          if(!protect)el.value='';
       }
       $('saveStatus').textContent='';
    };
 }
 const picker=$('backupFile'), status=$('restoreStatus'), review=$('review'), panel=$('reviewData');
 const pass=$('unlockPass');
 let file, candidate;
 function invalidate(){
    candidate=null;
    panel.hidden=true;
    panel.replaceChildren();
    status.textContent='';
    review.hidden=false;
 }
 pass.oninput=invalidate;
 picker.onchange=async()=>{
    invalidate();
    file=null;
    pass.value='';
    pass.disabled=$('unlock').hidden=review.disabled=true;
    const selected=picker.files[0];
    if(!selected)return;
    try{
       if(selected.size>8192)throw Error('Bitte eine JSON-Sicherung bis 8 KiB auswählen.');
       const text=await selected.text();
       if(selected!==picker.files[0])return;
       file=backupFile.parse(text);
       pass.disabled=$('unlock').hidden=!file.encrypted;
       pass.required=file.encrypted;
       review.disabled=false;
    }catch(e){status.textContent=e.message}
 };
 $('restoreForm').onsubmit=event=>{
    event.preventDefault();
    event.stopPropagation();
    if(!file)return;
    guard(async()=>{
       picker.disabled=pass.disabled=review.disabled=true;
       status.classList.add('working');
       try{
          if(!candidate){
             status.textContent=file.encrypted?'Datei wird entschlüsselt …':'Sicherung wird geprüft …';
             const data=await backupFile.open(file,pass.value);
             const profile=await api('backup-check',{backup:data});
             if(!panel.isConnected)return;
             candidate=data;
             pass.value='';
             pass.required=false;
             $('unlock').hidden=review.hidden=true;
             status.textContent='';
             panel.innerHTML=`<h3>Einstellungen prüfen</h3>${list({WLAN:data.wifi.ssid,Drucker:data.printer?('X1 Carbon ('+data.printer.ip+')'):'Kein Drucker',Lichtprofil:profile.name,WLED:profile.pixels+' LEDs ('+stripType(profile)+')',Analogausgang:profile.analog?deviceName(profile):'Aus',Klemmen:mapping(profile)})}
             ${setup?`${flag('Anderes WLAN verwenden','changeWifi',false)}
             <div id="otherWifi" class="stack" hidden>
             ${input('Netzwerkname (SSID)','newSsid','','text','disabled required maxlength="32" autocomplete="off"')}
             ${input('WLAN-Passwort','newWifiPass','','password','disabled maxlength="63" autocomplete="off"')}</div>`:
             flag('Aktuelles WLAN beibehalten','keepWifi',false)}
             <p class="note">Prüfe die Klemmenbelegung. Beim Neustart läuft die gespeicherte Startanimation. Melde dich anschließend mit dem Admin-Passwort der Sicherung an.</p>
             <button class="primary" id="restoreNow">${setup?'WLAN testen und wiederherstellen':'Wiederherstellen und neu starten'}</button>`;
             panel.hidden=false;
             if(setup)$('changeWifi').onchange=()=>{
                status.textContent='';
                $('newSsid').disabled=$('newWifiPass').disabled=$('otherWifi').hidden=!$('changeWifi').checked;
             };
             return;
          }
          const keepWifi=!setup && $('keepWifi').checked;
          const wifi=setup && $('changeWifi').checked?
              {ssid:$('newSsid').value,password:$('newWifiPass').value}:candidate.wifi;
          const ssid=keepWifi?state.ssid:wifi.ssid;
          if(!await ask('Sicherung wiederherstellen?','Die Sicherung ersetzt alle Einstellungen und den Admin-Zugang. PandaLED startet neu und verbindet sich mit dem WLAN „'+ssid+'“.','Wiederherstellen',{symbol:'backup',danger:true}))return;
          panel.inert=true;
          const submit=$('restoreNow');
          if(setup)await progress(submit,'WLAN wird getestet …',()=>testWifi(wifi,status));
          status.textContent='Einstellungen werden gespeichert …';
          await progress(submit,'Sicherung wird übernommen …',()=>api('restore',{backup:{...candidate,wifi},keepWifi,confirm:true}));
          const target=setup?portal:state;
          const address=setup || ssid===state.ssid ? boardLinks(target) : 'die neue IP-Adresse des Boards aus deinem Router';
          restarting(`Sicherung übernommen. Verbinde dich mit ${esc(ssid)} und öffne ${address}. Melde dich mit dem Admin-Passwort der Sicherung an.`);
       }catch(e){status.textContent=e.message;throw e}
       finally{
          status.classList.remove('working');
          panel.inert=false;
          picker.disabled=review.disabled=false;
          pass.disabled=!!candidate || !file.encrypted;
       }
    });
 };
}
