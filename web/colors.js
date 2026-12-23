// Hex always describes RGB. The independent white emitter never changes its value.
function colorInput(label,id,value,white=0){
 return `<div class="colorInput"><label for="${id}">${label}</label>
 <button type="button" class="colorButton" id="${id}" aria-haspopup="dialog" value="${hex(value)}" data-white="${white}" data-picker="${label}">
 <span class="sample"></span><span class="code"></span><span class="whiteValue"></span>${icon('arrow')}</button></div>`;
}
function hasWhite(){
 return $('rgbw') ? $('rgbw').value==='1' : cfg.rgbw;
}
function displayColor(value,w){
 const boosted=[16,8,0].map(shift=>Math.min(255,((value>>shift)&255)+w));
 return `rgb(${boosted.join(',')})`;
}
function paintButton(b){
 const w=hasWhite()?Number(b.dataset.white):0;
 b.querySelector('.sample').style.background=displayColor(rgb(b.value),w);
 b.querySelector('.code').textContent=b.value.toUpperCase();
 b.querySelector('.whiteValue').textContent=hasWhite()?'W '+w:'';
}
function colorDialog(target){
 const white=hasWhite();
 const dialog=document.createElement('dialog');
 dialog.id='picker';
 dialog.setAttribute('aria-labelledby','pickerTitle');
 dialog.innerHTML=`<form class="stack">
  <div class="row between"><h2 id="pickerTitle">${target.dataset.picker}</h2><span class="sample" id="sample"></span></div>
  <div id="spectrum" aria-hidden="true"><i></i></div>
  <input id="hue" type="range" min="0" max="359" aria-label="Farbton">
  <div class="presets">${['FFFFFF','FFB35C','FF4343','FFD329','00AE42','159AFF','7844FF','FA50AD'].map(c=>
    `<button type="button" aria-label="Farbe #${c}" data-hex="${c}" style="--preset:#${c}"></button>`).join('')}</div>
  <div class="rgbFields"><label>Hex<input id="hexValue" autocomplete="off" spellcheck="false" maxlength="7" required pattern="#?[0-9A-Fa-f]{6}" title="Sechs Hex-Zeichen, z. B. #00AE42"></label>
  ${['R','G','B'].map(v=>number(v,'pick'+v,0,0,255)).join('')}</div>
  ${white?`<div class="whiteRow"><label>Weißkanal<input type="range" min="0" max="255" id="whiteSlider"></label>${number('W','pickW',target.dataset.white,0,255)}</div>`:''}
  <p class="warn" role="alert" hidden id="black">Mindestens ein Kanal muss leuchten.</p>
  <div class="row"><button id="cancelColor" type="button" class="grow">Abbrechen</button><button type="submit" class="primary grow">Übernehmen</button></div>
 </form>`;
 document.body.append(dialog);
 dialog.onclose=()=>dialog.remove();
 $('cancelColor').onclick=()=>dialog.close();
 const channels=['R','G','B'].map(v=>$('pick'+v));
 const plane=$('spectrum'), hue=$('hue'), code=$('hexValue');
 let h=0,s=0,v=0,packed=0;
 const w=()=>white?Number($('pickW').value):0;
 function paint(){
    plane.style.setProperty('--h',h);
    plane.firstChild.style.left=(100*s)+'%';
    plane.firstChild.style.top=(100-100*v)+'%';
    $('sample').style.background=displayColor(packed,w());
    $('black').hidden=true;
 }
 function sync(value,source){
    packed=value;
    const bytes=[value>>16,(value>>8)&255,value&255];
    if(source!=='hex')code.value=hex(value).toUpperCase();
    if(source!=='rgb')channels.forEach((field,i)=>field.value=bytes[i]);
    if(source!=='plane'){
       const [r,g,b]=bytes, hi=Math.max(...bytes), delta=hi-Math.min(...bytes);
       if(delta)h=(60*(hi===r?(g-b)/delta:hi===g?2+(b-r)/delta:4+(r-g)/delta)+360)%360;
       hue.value=Math.round(h)%360;
       s=hi?delta/hi:0;
       v=hi/255;
    }
    paint();
 }
 function fromPlane(){
    function component(n){
       const k=(n+h/60)%6;
       return Math.round(255*v*(1-s*Math.max(0,Math.min(k,4-k,1))));
    }
    sync((component(5)<<16)|(component(3)<<8)|component(1),'plane');
 }
 function move(e){
    const box=plane.getBoundingClientRect();
    const clamp=n=>Math.min(1,Math.max(0,n));
    s=clamp((e.clientX-box.left)/box.width);
    v=1-clamp((e.clientY-box.top)/box.height);
    fromPlane();
 }
 plane.onpointerdown=e=>{plane.setPointerCapture(e.pointerId);move(e)};
 plane.onpointermove=e=>{if(plane.hasPointerCapture(e.pointerId))move(e)};
 hue.oninput=()=>{h=Number(hue.value);fromPlane()};
 code.oninput=()=>{if(code.validity.valid)sync(parseInt(code.value.replace('#',''),16),'hex')};
 for(const c of channels)c.oninput=()=>{
    if(channels.every(field=>field.validity.valid))
       sync(channels.reduce((n,field)=>n*256+Number(field.value),0),'rgb');
 };
 for(const b of dialog.querySelectorAll('[data-hex]'))b.onclick=()=>sync(parseInt(b.dataset.hex,16));
 if(white){
    $('whiteSlider').value=w();
    $('whiteSlider').oninput=()=>{$('pickW').value=$('whiteSlider').value;paint()};
    $('pickW').oninput=()=>{if($('pickW').validity.valid){$('whiteSlider').value=w();paint()}};
 }
 dialog.querySelector('form').onsubmit=e=>{
    e.preventDefault();
    if(!packed&&!w()){$('black').hidden=false;return}
    target.value=hex(packed);
    target.dataset.white=w();
    paintButton(target);
    dialog.close();
 };
 sync(rgb(target.value));
 dialog.showModal();
}
