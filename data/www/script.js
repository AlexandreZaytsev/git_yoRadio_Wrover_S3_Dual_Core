var hostname = window.location.hostname;
var modesd = false;
var bigplaylist = false;
const query = window.location.search;
const params = new URLSearchParams(query);
const yoTitle = 'ёRadio';

//var autoPleditor = params.has('pleditor');
var autoPleditor = params.has('pleditor') || window.location.hash.indexOf('pleditor') >= 0;


let audiopreview=null;
if(params.size>0){
  if(params.has('host')) hostname=params.get('host');
}
var websocket;
var wserrcnt = 0;
var wstimeout, pongtimeout;
var loaded = false;
var currentItem = 0;
var playlistmod = new Date().getTime();

//var tuneRole = '';   // алиса: фильтр BT-целей на странице маршрутов ('' = out, 'in' = входные)

window.addEventListener('load', onLoad);

function loadCSS(href){ const link = document.createElement("link"); link.rel = "stylesheet"; link.href = href; document.head.appendChild(link); }
function loadJS(src, callback){ const script = document.createElement("script"); script.src = src; script.type = "text/javascript"; script.async = true; script.onload = callback; document.head.appendChild(script); }

// алиса: подвал — версия прошивки + тег релиза из variables.js
function setVersionText(){
  const el = getId("version");
  if(el) el.innerText = ` | v${yoVersion}` + (window.yoBuild ? ` · ${yoBuild}` : '');
}

function initWebSocket() {
  clearTimeout(wstimeout);
  console.log('Trying to open a WebSocket connection...');
  websocket = new WebSocket(`ws://${hostname}/ws`);
  websocket.onopen    = onOpen;
  websocket.onclose   = onClose;
  websocket.onmessage = onMessage;
}
function onLoad(event) { initWebSocket(); }
function pingUp(){
  if(!['/','/index.html'].includes(window.location.pathname)) return;
  pongtimeout = setTimeout(() => {
    if(!bigplaylist){
      console.log('Connection closed');
      websocket.close();
    }
  }, 5000);
}
function onOpen(event) {
  console.log('Connection opened');
  pingUp();
  continueLoading(playMode); //playMode in variables.js
  loaded = true;
  wserrcnt=0;
}
function onClose(event) {

  btListFetched = false;   // алиса: после переподключения ws список целей перезапрашиваем
  btSaved = [];            // и копилку потока чистим — иначе задвоение строк

  wserrcnt++;
  //console.log('Connection closed');
  clearTimeout(pongtimeout);
  wstimeout=setTimeout(initWebSocket, wserrcnt<10?2000:120000);
}
function secondToTime(seconds){
  if(seconds>=3600){
    return new Date(seconds * 1000).toISOString().substring(11, 19);
  }else{
    return new Date(seconds * 1000).toISOString().substring(14, 19);
  }
}

function showById(show,hide){
  show.forEach(item=>{ const el = getId(item); if(el) el.classList.remove('hidden'); });
  hide.forEach(item=>{ const el = getId(item); if(el) el.classList.add('hidden'); });
}


function onMessage(event) {
  try{
    const data = JSON.parse(escapeData(event.data));
    /*ir*/
    if(typeof data.ircode !== 'undefined'){
      getId('protocol').innerText=data.protocol;
      classEach('irrecordvalue', function(el){ if(el.hasClass("active")) el.innerText='0x'+data.ircode.toString(16).toUpperCase(); });
      return;
    }
    if(typeof data.irvals !== 'undefined'){
      classEach('irrecordvalue', function(el,i){ var val = data.irvals[i]; if(val>0) el.innerText='0x'+val.toString(16).toUpperCase(); else el.innerText=""; });
      return;
    }
    /*end ir*/
    if(typeof data.redirect !== 'undefined'){
      getId("mdnsnamerow").innerHTML=`<h3 style="line-height: 37px;color: #aaa; margin: 0 auto;">redirecting to ${data.redirect}</h3>`;
      setTimeout(function(){ window.location.href=data.redirect; }, 4000);
      return;
    }
    if(typeof data.playermode !== 'undefined') { //Web, SD
      modesd = data.playermode=='modesd';
      classEach('modeitem', function(el){ el.classList.add('hidden') });
      if(modesd) showById(['modesd', 'sdsvg'],['plsvg']); else showById(['modeweb','plsvg','bitinfo'],['sdsvg','snuffle']);
      showById(['volslider'],['sdslider']);
      
      //getId('toggleplaylist').classList.remove('active');
        const tp = getId('toggleplaylist');
        if(tp) tp.classList.remove('active');


      setPlaylistMod();
      generatePlaylist(`http://${hostname}/data/playlist.csv`+"?"+playlistmod);
      return;
    }
/*
    if(typeof data.sdinit !== 'undefined') {
      if(data.sdinit==1) {
        getId('playernav').classList.add("sd");
       // getId('volmbutton').classList.add("hidden");
      }else{
        getId('playernav').classList.remove("sd");
       // getId('volmbutton').classList.remove("hidden");
      }
    }
*/
if(typeof data.sdinit !== 'undefined') {
      const pn = getId('playernav');
      if(pn) pn.classList.toggle("sd", data.sdinit==1);
    }

    if(typeof data.sdpos !== 'undefined' && getId("sdpos")){
      if(data.sdtpos==0 && data.sdtend==0){
        getId("sdposvalscurrent").innerHTML="00:00";
        getId("sdposvalsend").innerHTML="00:00";
        getId("sdpos").value = data.sdpos;
        fillSlider(getId("sdpos"));
      }else{
        getId("sdposvalscurrent").innerHTML=secondToTime(data.sdtpos);
        getId("sdposvalsend").innerHTML=secondToTime(data.sdtend);
        getId("sdpos").value = data.sdpos;
        fillSlider(getId("sdpos"));
      }
      return;
    }
    if(typeof data.sdmin !== 'undefined' && getId("sdpos")){
      getId("sdpos").attr('min',data.sdmin); 
      getId("sdpos").attr('max',data.sdmax); 
      return;
    }

        if(typeof data.snuffle!== 'undefined'){
      const sf = getId("snuffle");
      if(sf) sf.classList.toggle("checked", data.snuffle==1);
      return;
    }


    if(typeof data.mute !== 'undefined'){
      const mb = getId('mutebutton');
      if(mb) mb.classList.toggle('active', data.mute==1);
      return;
    }


 /*алиса: маршруты аудио (этап 9, шаг 3)*/
    if(typeof data.route !== 'undefined'){
      if(typeof routeUpdate === 'function') routeUpdate(data.route);
      return;
    }

    /*алиса: BT-скан — найденные устройства (Б1: ключ переименован из btlist)*/
    if(typeof data.btscanlist !== 'undefined'){
      if(typeof fillBtScanList === 'function') fillBtScanList(data.btscanlist);
      return;
    }
    /*алиса (Б1): сохранённые BT-цели — поток записей + маркер конца списка*/
    if(typeof data.btitem !== 'undefined'){
      if(typeof btItemAdd === 'function') btItemAdd(data.btitem);
      return;
    }
    if(typeof data.btend !== 'undefined'){
      if(typeof btListDone === 'function') btListDone(data.btend);
      return;
    }

 /*алиса (Б2): CONN — статус коннекта BT-цели из Wrover:
      1 = подключилось (подтверждённый коннект по MAC), 0 = не вышло.
      Снимает надпись «подключаю: …» в BT-менеджере маршрутов */
    if(typeof data.conn !== 'undefined'){
      if(typeof btConnState === 'function') btConnState(data.conn == 1 || data.conn === "1");
      return;
    }   

    // алиса (И13): сброс списка BT-целей подтверждён — чистим панель
    if(typeof data.btreset !== 'undefined'){
      const list = getId('btsavedlist');
      if(list) list.innerHTML = '';
      return;
    }

    if(typeof data.btsaved !== 'undefined'){
  const btn = getId('btsavelist');
  if(btn){ btn.textContent = 'Saved'; setTimeout(function(){ btn.textContent = 'Save'; }, 2000); }
  return;
}

 /*алиса: wifi scan — список сетей из эфира (шаг 2: склейка фронта)*/
    if(typeof data.scanlist !== 'undefined'){
      if(typeof fillWifiList === 'function') fillWifiList(data.scanlist);
      return;
    }
    if(typeof data.wificur !== 'undefined'){
      const cur = ("" + data.wificur).trim();
      document.querySelectorAll("#group_wifi .credential").forEach(row=>{
        const inp = row.getElementsByTagName("input");
        row.classList.toggle("current", inp[0].value.trim() === cur);
      });
      return;
    }
    
    if(typeof data.wifisaved !== 'undefined'){
      //алиса: фикс W-01 — сервер подтвердил запись wifi.csv, перечитываем и рисуем
      wifiImportRefreshed = true;
      wifiImportDone();
      getWiFi(`http://${hostname}/data/wifi.csv`+"?"+new Date().getTime());
      return;
    }

/*    
    //алиса: BT-цель (этап 9, шаг 8) — подтверждение сохранения из морды
    if(typeof data.savedbt !== 'undefined'){
      const btn = document.querySelector('[data-command="btsave"]');
      if(btn){
        if(!btn.dataset.label) btn.dataset.label = btn.textContent;
        btn.textContent = "Saved";
        setTimeout(function(){ btn.textContent = btn.dataset.label; }, 2000);
      }
      return;
    }
*/    

/*
    // алиса (И13): поток BT-целей и скан — из routes.js переехали сюда
    if(typeof data.btitem !== 'undefined'){ btItemAdd(data.btitem); return; }
    if(typeof data.btend  !== 'undefined'){ btListDone(); return; }
    if(typeof data.btscanlist !== 'undefined'){ fillBtScanList(data.btscanlist); return; }
*/

    if(typeof data.payload !== 'undefined'){
      data.payload.forEach(item=> {
        setupElement(item.id, item.value);
      });
    }else{
      if(typeof data.current !== 'undefined') { setCurrentItem(data.current); return; }
      if(typeof data.file !== 'undefined') { setPlaylistMod(); generatePlaylist(data.file+"?"+playlistmod); websocket.send('submitplaylistdone=1'); return; }
      
      //if(typeof data.act !== 'undefined'){ data.act.forEach(showclass=> { classEach(showclass, function(el) { el.classList.remove("hidden"); }); }); return; }
      if(typeof data.act !== 'undefined'){ data.act.forEach(showclass=> { classEach(showclass, function(el) { el.classList.remove("hidden"); }); }); if(getId('settingscontent')) anchorRefresh(); return; }

      
      
      if(typeof data.mdns !== 'undefined'){
        const rhost = (hostname==`${data.mdns}.local`)?data.ipaddr:`${data.mdns}.local`;
        getId("radiolink").innerHTML=`<a href="http://${rhost}/settings.html">http://${rhost}/</a>`;
      }
      Object.keys(data).forEach(key=>{
        setupElement(key, data[key]);
      });
    }
  }catch(e){
    console.log("ws.onMessage error:", event.data);
  }
}
function escapeData(data){
  let m=data.match(/{.+?:\s"(.+?)"}/);
  if(m!==null){
    let m1 = m[1];
    if(m1.indexOf('"') !== -1){
      let mq=m1.replace(/["]/g, '\\\"');
      return data.replace(m1,mq);
    }
  }
  return data;
}
function getId(id,patent=document){
  return patent.getElementById(id);
}
function classEach(classname, callback) {
  document.querySelectorAll(`.${classname}`).forEach((item, index) => callback(item, index));
}
function quoteattr(s) {
  return ('' + s)
    .replace(/&/g, '&amp;')
    .replace(/'/g, '&apos;')
    .replace(/"/g, '&quot;')
    .replace(/</g, '&lt;');
}
HTMLElement.prototype.attr = function(name, value=null){
  if(value!==null){
    return this.setAttribute(name, value);
  }else{
    return this.getAttribute(name);
  }
}
HTMLElement.prototype.hasClass = function(className){
  return this.classList.contains(className);
}
function fillSlider(sl){
  const slaveid = sl.dataset.slaveid;
  const value = (sl.value-sl.min)/(sl.max-sl.min)*100;
  if(slaveid) getId(slaveid).innerText=sl.value;
  sl.style.background = 'linear-gradient(to right, var(--accent-dark) 0%,  var(--accent-dark) ' + value + '%, var(--odd-bg-color) ' + value + '%, var(--odd-bg-color) 100%)';
}
function setupElement(id,value){
  const element = getId(id);
  if(id=="rssi"){ clearTimeout(pongtimeout); pingUp(); }
  if(element){
    if(id=="heap"){
      element.style.width=`${value}%`;
      return;
    }
    if(element.classList.contains("checkbox")){
      element.classList.remove("checked");
      if(value) element.classList.add("checked");
    }
    if(element.classList.contains("classchange")){
      element.attr("class", "classchange");
      element.classList.add(value);
    }
    if(element.classList.contains("text")){
      element.innerText=value;
      if(id=='meta' || id=='nameset') setCurrentItem(currentItem);
    }
    if(element.type==='text' || element.type==='number' || element.type==='password'){
      element.value=value;
    }
    if(element.type==='range'){
      element.value=value;
      fillSlider(element);
    }
  }
}
/***--- playlist ---***/
function setCurrentItem(item){
  currentItem=item;
  const playlist = getId("playlist");
  if(!playlist) return;               // алиса: страница без плейлиста — только запомнить номер
  let topPos = 0, lih = 0;
  playlist.querySelectorAll('li').forEach((item, index)=>{ item.attr('class','play'); if(index+1==currentItem){ item.classList.add("active"); topPos = item.offsetTop; lih = item.offsetHeight; } });
  playlist.scrollTo({ top: (topPos-playlist.offsetHeight/2+lih/2), left: 0, behavior: 'smooth' });
}
function initPLEditor(){
  ple= getId('pleditorcontent');
  if(!ple) return;
  let html='';
  ple.innerHTML="";
  pllines = getId('playlist').querySelectorAll('li');
  pllines.forEach((item,index)=>{
    html+=`<li class="pleitem" id="${'plitem'+index}"><span class="grabbable" draggable="true">${("00"+(index+1)).slice(-3)}</span>
      <span class="pleinput plecheck"><input type="checkbox" class="plcb" /></span>
      <input class="pleinput plename" type="text" value="${quoteattr(item.dataset.name)}" maxlength="140" />
      <input class="pleinput pleurl" type="text" value="${item.dataset.url}" maxlength="140" />
      <span class="pleinput pleplay" data-command="preview">&#9658;</span>
      <input class="pleinput pleovol" type="number" min="-64" max="64" step="1" value="${item.dataset.ovol}" />
      </li>`;
  });
  ple.innerHTML=html;
}
function handlePlaylistData(fileData) {
  const ul = getId('playlist');
  ul.innerHTML='';
  if (!fileData) return;
  const lines = fileData.split('\n');
  let li='', html='';
  for(var i = 0;i < lines.length;i++){
    let line = lines[i].split('\t');
    if(line.length==3){
      const active=(i+1==currentItem)?' class="active"':'';
      li=`<li${active} attr-id="${i+1}" class="play" data-name="${line[0].trim()}" data-url="${line[1].trim()}" data-ovol="${line[2].trim()}"><span class="text">${line[0].trim()}</span><span class="count">${i+1}</span></li>`;
      html += li;
    }
  }

  ul.innerHTML=html;
  setCurrentItem(currentItem);
  initPLEditor();
  const saveBtn = document.querySelector('#pleditor .fb[data-command="plsubmit"]');
  if(saveBtn) saveBtn.classList.toggle('hidden', modesd);


  const snufBtn = getId('snuffle');
  if(snufBtn) snufBtn.classList.toggle('hidden', !modesd);

  bigplaylist = false;
  if(autoPleditor){ autoPleditor = false; toggleTarget(0, 'pleditorwrap'); }

}
function generatePlaylist(path){
  if(!getId('playlist')) return;      // алиса: на этой странице плейлиста нет

  path = path.replace(/:\/\/.+?\//, `://${hostname}/`);
  getId('playlist').innerHTML='<div id="progress"><span id="loader"></span></div>';
  bigplaylist = true;
  fetch(path).then(response => response.text()).then(plcontent => { 
          handlePlaylistData(plcontent);
        }).catch(() => {
          handlePlaylistData(null);
        });
}
function plAdd(){
  let ple=getId('pleditorcontent');
  let plitem = document.createElement('li');
  let cnt=ple.getElementsByTagName('li');
  plitem.attr('class', 'pleitem');
  plitem.attr('id', 'plitem'+(cnt.length));
  plitem.innerHTML = '<span class="grabbable" draggable="true">'+("00"+(cnt.length+1)).slice(-3)+'</span>\
      <span class="pleinput plecheck"><input type="checkbox" /></span>\
      <input class="pleinput plename" type="text" value="" maxlength="140" />\
      <input class="pleinput pleurl" type="text" value="" maxlength="140" />\
      <span class="pleinput pleplay" data-command="preview">&#9658;</span>\
      <input class="pleinput pleovol" type="number" min="-30" max="30" step="1" value="0" />';
  ple.appendChild(plitem);
  ple.scrollTo({
    top: ple.scrollHeight,
    left: 0,
    behavior: 'smooth'
  });
}
function plRemove(){
  let items=getId('pleditorcontent').getElementsByTagName('li');
  let pass=[];
  for (let i = 0; i <= items.length - 1; i++) {
    if(items[i].getElementsByTagName('span')[1].getElementsByTagName('input')[0].checked) {
      pass.push(items[i]);
    }
  }
  if(pass.length==0) {
    alert('Choose something first');
    return;
  }
  for (var i = 0; i < pass.length; i++)
  {
    pass[i].remove();
  }
  items=getId('pleditorcontent').getElementsByTagName('li');
  for (let i = 0; i <= items.length-1; i++) {
    items[i].getElementsByTagName('span')[0].innerText=("00"+(i+1)).slice(-3);
  }
}
function submitPlaylist(){
  var items=getId("pleditorcontent").getElementsByTagName("li");
  var output="";
  for (var i = 0; i <= items.length - 1; i++) {
    inputs=items[i].getElementsByTagName("input");
    if(inputs[1].value == "" || inputs[2].value == "") continue;
    let ovol = inputs[3].value;
    if(ovol < -30) ovol = -30;
    if(ovol > 30) ovol = 30;
    output+=inputs[1].value+"\t"+inputs[2].value+"\t"+inputs[3].value+"\n";
  }
  let file = new File([output], "tempplaylist.csv",{type:"text/plain;charset=utf-8", lastModified:new Date().getTime()});
  let container = new DataTransfer();
  container.items.add(file);
  let fileuploadinput=getId("file-upload");
  fileuploadinput.files = container.files;
  doPlUpload(fileuploadinput);
  toggleTarget(0, 'pleditorwrap');
}
function setPlaylistMod(){
  playlistmod = new Date().getTime();
  localStorage.setItem("playlistmod", playlistmod);
}
function doPlUpload(finput) {
  //playlistmod = new Date().getTime();
  websocket.send("submitplaylist=1");
  var formData = new FormData();
  formData.append("plfile", finput.files[0]);
  var xhr = new XMLHttpRequest();
  xhr.open("POST",`http://${hostname}/upload?type=playlist`,true);
  xhr.send(formData);
  finput.value = '';
}
/***--- eof playlist ---***/
function toggleTarget(el, id){
  const target = getId(id);
/*
  if(id=='pleditorwrap'){
    audiopreview.pause();
    audiopreview.src='';
    getId('previewinfo').innerHTML='';
  }
*/
  if(id=='pleditorwrap'){
    audiopreview.pause();
    audiopreview.src='';
    getId('previewinfo').innerHTML='';
    const back = localStorage.getItem('pleditorReturn');
    if(back && target && !target.classList.contains('hidden')){
      localStorage.removeItem('pleditorReturn');
      window.location.href = `http://${hostname}/routes.html${back}`;
    }
  }


  if(target){
/*
    if(id=='pleditorwrap' && modesd) {
      getId('sdslider').classList.toggle('hidden');
      getId('volslider').classList.toggle('hidden');
      getId('bitinfo').classList.toggle('hidden');
      getId('snuffle').classList.toggle('hidden');
    }else target.classList.toggle("hidden");
*/
    target.classList.toggle("hidden");

    const trg = getId(target.dataset.target);
    if(trg) trg.classList.toggle("active");
  }
}



function checkboxClick(cb, command){
  cb.classList.toggle("checked");
  websocket.send(`${command}=${cb.classList.contains("checked")?1:0}`);
}

/*
function sliderInput(sl, command){
  websocket.send(`${command}=${sl.value}`);
  fillSlider(sl);
}
*/

function sliderInput(sl, command){
  websocket.send(`${command}=${sl.value}`);
  fillSlider(sl);
  if(command=='volume'){ const mb = getId('mutebutton'); if(mb) mb.classList.remove('active'); }
}



function getWiFi(path){
  var xhr = new XMLHttpRequest();
  xhr.onreadystatechange = function() {
    if (xhr.readyState == 4) {
      if (xhr.status == 200) {
        handleWiFiData(xhr.responseText);
      } else {
        handleWiFiData(null);
      }
    }
  };
  xhr.open("GET", path);
  xhr.send(null);
}
function applyTZ(){
  websocket.send("tzh="+getId("tzh").value);
  websocket.send("tzm="+getId("tzm").value);
  websocket.send("sntp2="+getId("sntp2").value);
  websocket.send("sntp1="+getId("sntp1").value);
}
function rebootSystem(info){
  getId("settingscontent").innerHTML=`<h2>${info}</h2>`;
  getId("settingsdone").classList.add("hidden");
  getId("navigation").classList.add("hidden");
  setTimeout(function(){ window.location.href=`http://${hostname}/`; }, 5000);
}


//алиса

//алиса: wifi scan — список сетей из эфира (идея Pako2/RadioESP32, нативный select)
function fillWifiList(list){
  const sel = getId("wifiscanlist");
  if(!sel) return;

  //снять спиннерпосле сканрования и показать список сканирования  
    const sb = document.querySelector('[data-command="wifiscan"]');
    if(sb) sb.classList.remove("scanning");
    const sl = getId("wifiscanlist");
    if(sl) sl.classList.remove("scanning");


  sel.innerHTML = '<option value="">— вручную —</option>';
  list.sort((a,b)=>b.rssi-a.rssi);                 // сильные сигналы сверху
  for(const net of list){
    if(!net.ssid) continue;                        // скрытые сети — только руками
    const opt = document.createElement("option");
    const pct = Math.min(Math.max(2*(net.rssi+100),0),100);
    opt.textContent = `${net.ssid} — ${pct}%${net.lock?" [pass]":""}`;
    opt.value = net.ssid;
    sel.appendChild(opt);
  }
  sel.onchange = function(){ pickWifi(sel); };     // обработчик из JS, не из разметки
  sel.classList.remove("hidden");
}


//алиса: пустой ряд в хвост списка + фокус на ssid
function wifiAddRow(){
  const list = getId("wifilist");
  if(!list) return;
  const idx = list.querySelectorAll(".credential").length;
  list.insertAdjacentHTML("beforeend", wifiRowHTML(idx, "", "", ""));
  wireWifiRows();
  const rows = list.querySelectorAll(".credential");
  const row = rows[rows.length-1];
  row.scrollIntoView({behavior:'smooth', block:'center'});
  row.getElementsByTagName("input")[0].focus();
}

//алиса: выбор из скана — существующая сеть → фокус на её ряд, новая → ряд в хвост
function pickWifi(sel){
  const ssid = sel.value;
  if(!ssid) return;
  let target = null;
  document.querySelectorAll("#group_wifi .credential").forEach(row=>{
    if(row.getElementsByTagName("input")[0].value.trim() === ssid) target = row;
  });
  if(target){
    target.scrollIntoView({behavior:'smooth', block:'center'});
    target.getElementsByTagName("input")[1].focus();
  }else{
    wifiAddRow();
    const rows = getId("wifilist").querySelectorAll(".credential");
    const row = rows[rows.length-1];
    row.getElementsByTagName("input")[0].value = ssid;
    row.getElementsByTagName("input")[1].focus();
  }
  sel.selectedIndex = 0;
}





//алиса: шаблон ряда wifi — ssid/pass/label + крестик удаления
/*
function wifiRowHTML(idx, ssid, pass, label){
  return `<div class="flex-row credential">
    <div class="inputwrap">
      <span class="inputtitle">ssid</span>
      <input type="text" id="ssid${idx}" class="textinput" name="ssid" value="${quoteattr(ssid)}" maxlength="30" autocomplete="off" />
    </div>
    <div class="inputwrap">
      <span class="inputtitle">pass</span>
      <input type="text" id="pass${idx}" class="textinput" name="pass" value="" placeholder="**********" maxlength="40" autocomplete="off" readonly="readonly" data-pass="${quoteattr(pass)}" onfocus="this.removeAttribute('readonly')" />
    </div>
    <div class="inputwrap">
      <span class="inputtitle">label</span>
      <input type="text" id="label${idx}" value="${quoteattr(label)}" maxlength="15" placeholder="short name" />
    </div>
    <span class="delwifi fb tool" title="remove">&#10005;</span>
  </div>`;
}
*/
//алиса: шаблон ряда wifi — ssid/pass/label + роль (source/repeater) + крестик удаления
function wifiRowHTML(idx, ssid, pass, label, role){
  const rpt = (role === "rpt");
  return `<div class="flex-row credential">
    <div class="inputwrap">
      <span class="inputtitle">ssid</span>
      <input type="text" id="ssid${idx}" class="textinput" name="ssid" value="${quoteattr(ssid)}" maxlength="30" autocomplete="off" />
    </div>
    <div class="inputwrap">
      <span class="inputtitle">pass</span>
      <input type="text" id="pass${idx}" class="textinput" name="pass" value="" placeholder="**********" maxlength="40" autocomplete="off" readonly="readonly" data-pass="${quoteattr(pass)}" onfocus="this.removeAttribute('readonly')" />
    </div>
    <div class="inputwrap">
      <span class="inputtitle">label</span>
      <input type="text" id="label${idx}" value="${quoteattr(label)}" maxlength="15" placeholder="short name" />
    </div>
    <span class="wif-role${rpt?" rpt":""}" data-role="${rpt?"rpt":""}" title="role: ${rpt?"repeater":"source"}">&#9679;</span>
    <span class="delwifi fb tool" title="remove">&#10005;</span>
  </div>`;
}



//алиса: навешиваем крестики на все ряды (вызывается после каждого рендера)
/*
function wireWifiRows(){
  document.querySelectorAll("#group_wifi .delwifi").forEach(del=>{
    del.onclick = function(){ del.closest(".credential").remove(); };
  });
}
*/
//алиса: навешиваем крестики и тумблеры ролей на все ряды
function wireWifiRows(){
  document.querySelectorAll("#group_wifi .delwifi").forEach(del=>{
    del.onclick = function(){ del.closest(".credential").remove(); };
  });
  document.querySelectorAll("#group_wifi .wif-role").forEach(r=>{
    r.onclick = function(){
      const toRpt = r.dataset.role !== "rpt";
      r.dataset.role = toRpt ? "rpt" : "";
      r.title = toRpt ? "role: repeater" : "role: source";
      r.classList.toggle("rpt", toRpt);
    };
  });
}



//алиса: рендер списка — только заполненные строки из wifi.csv
function handleWiFiData(fileData) {
 if(getId('wifirptlist')){ handleWiFiDataRoutes(fileData); return; }


  const list = getId("wifilist");
  if(!list) return;
  list.innerHTML = "";
  if (!fileData) return;
  const lines = fileData.split('\n');
  let idx = 0, html = '';
  for (let i = 0; i < lines.length; i++){
    let line = lines[i].split('\t');
/*
    if(line.length == 3 && line[0].trim() != ""){
      html += wifiRowHTML(idx++, line[0].trim(), line[1].trim(), line[2].trim());
    }
 */
    if(line.length >= 2 && line[0].trim() != ""){
   //   html += wifiRowHTML(idx++, line[0].trim(), line[1].trim(), line.length>2?line[2].trim():"");
      html += wifiRowHTML(idx++, line[0].trim(), line[1].trim(), line.length>2?line[2].trim():"", line.length>3?line[3].trim():"");

    }
    

  }
  list.innerHTML = html;
  wireWifiRows();
}



function submitWiFi(){
  var output="";
  var items=document.getElementsByClassName("credential");
  for (var i = 0; i <= items.length - 1; i++) {
    var inputs=items[i].getElementsByTagName("input");
    if(inputs[0].value == "") continue;
    let ps=inputs[1].value==""?inputs[1].dataset.pass:inputs[1].value;

//    output+=inputs[0].value+"\t"+ps+"\n";
    // было: output+=inputs[0].value+"\t"+ps+"\n";
//    output+=inputs[0].value+"\t"+ps+"\t"+lb+"\n";  

//output+=inputs[0].value+"\t"+ps+"\t"+inputs[2].value+"\n";
    const roleEl = items[i].querySelector(".wif-role");
    const role = roleEl ? roleEl.dataset.role : "";
    output+=inputs[0].value+"\t"+ps+"\t"+inputs[2].value+"\t"+role+"\n";



  }
  if(output!=""){ // Well, let's say, quack.
    let file = new File([output], "tempwifi.csv",{type:"text/plain;charset=utf-8", lastModified:new Date().getTime()});
    let container = new DataTransfer();
    container.items.add(file);
    let fileuploadinput=getId("file-upload");
    fileuploadinput.files = container.files;
    var formData = new FormData();
    formData.append("wifile", fileuploadinput.files[0]);
    var xhr = new XMLHttpRequest();
    xhr.open("POST",`http://${hostname}/upload?type=wifi`,true);
    xhr.send(formData);
    fileuploadinput.value = '';
    getId("settingscontent").innerHTML="<h2>Settings saved. Rebooting...</h2>";
    getId("settingsdone").classList.add("hidden");
    getId("navigation").classList.add("hidden");
    setTimeout(function(){ window.location.href=`http://${hostname}/`; }, 10000);
  }
}

//алиса: live-save wifi — файл сохраняется, плата и страница не трогаются
function submitWiFiLive(){
  var output="";
  var items=document.getElementsByClassName("credential");
  for (var i = 0; i <= items.length - 1; i++) {
    var inputs=items[i].getElementsByTagName("input");
    if(inputs[0].value == "") continue;
    let ps=inputs[1].value==""?inputs[1].dataset.pass:inputs[1].value;
    
 //   output+=inputs[0].value+"\t"+ps+"\t"+inputs[2].value+"\n";
const roleEl = items[i].querySelector(".wif-role");
    const role = roleEl ? roleEl.dataset.role : "";
    output+=inputs[0].value+"\t"+ps+"\t"+inputs[2].value+"\t"+role+"\n";


  }
  if(output!=""){
    let file = new File([output], "tempwifi.csv",{type:"text/plain;charset=utf-8", lastModified:new Date().getTime()});
    let container = new DataTransfer();
    container.items.add(file);
    let fileuploadinput=getId("file-upload");
    fileuploadinput.files = container.files;
    var formData = new FormData();
    formData.append("wifile", fileuploadinput.files[0]);
    var xhr = new XMLHttpRequest();
    xhr.open("POST",`http://${hostname}/upload?type=wifi`,true);
    xhr.send(formData);
    fileuploadinput.value = '';
    const btn = document.querySelector('[data-command="wifisave"]');
    if(btn){ btn.textContent="Saved"; setTimeout(function(){ btn.textContent="Save"; }, 2000); }
  }
}

/*
//алиса: import wifi — выбранный файл уезжает как есть, сервер кладёт его в wifi.csv
function wifiImportFile(){
  const fi = getId("file-upload");
  if(!fi.files.length) return;
  const formData = new FormData();
  formData.append("wifile", fi.files[0]);
  const xhr = new XMLHttpRequest();
  xhr.open("POST",`http://${hostname}/upload`,true);
  xhr.send(formData);
  fi.value = '';
  getWiFi(`http://${hostname}/data/wifi.csv`+"?"+new Date().getTime());  // сервер перечитал csv — перерисовываем
}
*/
//алиса: import wifi — файл уезжает на сервер, перерисовка по подтверждению (wifisaved)
//фикс W-02: повторный POST при повторном событии отсечён флагом
var wifiImportBusy = false;
var wifiImportRefreshed = false;
var wifiImportFallback = null;

function wifiImportDone(){
  if(wifiImportBusy){
    wifiImportBusy = false;
    clearTimeout(wifiImportFallback);
  }
}

function wifiImportFile(){
  if(wifiImportBusy) return;
  const fi = getId("file-upload");
  if(!fi.files.length) return;
  wifiImportBusy = true;
  wifiImportRefreshed = false;
  const formData = new FormData();
  formData.append("wifile", fi.files[0]);
  const xhr = new XMLHttpRequest();
  xhr.onreadystatechange = function(){
    if(xhr.readyState === 4 && !wifiImportRefreshed){
      //страховка: если ws не доставил wifisaved — перечитываем через 1.2 с
      wifiImportFallback = setTimeout(function(){
        if(!wifiImportRefreshed) getWiFi(`http://${hostname}/data/wifi.csv`+"?"+new Date().getTime());
        wifiImportDone();
      }, 1200);
    }
  };
  xhr.open("POST",`http://${hostname}/upload?type=wifi`,true);
  xhr.send(formData);
  fi.value = '';
}

// ============================================================
// алиса (Б1/И13): BT-менеджер — блок Settings. bt.csv на S3 — источник истины.
// Ряды редактируются локально; Save перезаливает весь список
// (tempbt.csv через /upload?type=bt, без ребута). Роль: "" = выходная,
// "in" = входная (И13: заглушка — ▶ скрыт, коннект отвергается).
// ============================================================
var btListFetched = false;   // getbtlist отправлен один раз
var btSaved = [];            // копится из потока btitem, рендер на btend
var btScanChosen = null;     // подсветка выбора между сканами
var btScanGuard = null;

function btMaybeFetch(){
  if(btListFetched) return;
  if(typeof websocket !== 'undefined' && websocket && websocket.readyState === 1){
    websocket.send('getbtlist=1');
    btListFetched = true;
  }
}

function btRowHTML(mac, name, label, role, active){
  const isIn = (role === "in");
  return `<div class="flex-row credential${active?' current':''}">
    <div class="inputwrap">
      <span class="inputtitle">mac</span>
      <input type="text" class="textinput btmac" value="${quoteattr(mac)}" maxlength="17" placeholder="xx:xx:xx:xx:xx:xx" autocomplete="off" />
    </div>
    <div class="inputwrap">
      <span class="inputtitle">имя</span>
      <input type="text" class="textinput btname" value="${quoteattr(name)}" maxlength="32" autocomplete="off" />
    </div>
    <div class="inputwrap">
      <span class="inputtitle">лейбл</span>
      <input type="text" class="textinput btlabel" value="${quoteattr(label)}" maxlength="15" placeholder="short name" autocomplete="off" />
    </div>
    <span class="bt-role${isIn?" in":""}" data-role="${isIn?"in":""}" title="role: ${isIn?"in (source)":"out (consumer)"}">&#9679;</span>
    <span class="delwifi fb tool" title="Убрать цель">&#10005;</span>
  </div>`;
}

// алиса: tune — ряд настроек, замороженный: только просмотр
// алиса: tune — ряд настроек, замороженный. Крестик и точка роли удаляются
// прямо из разметки, ввод блокируется readonly — не зависит от style.css
function frozenRow(html){
  return html.replace('flex-row credential', 'flex-row credential frozen')
             .replace(/<span class="bt-role[^>]*>.*?<\/span>/, '')
             .replace(/<span class="wif-role[^>]*>.*?<\/span>/, '')
             .replace(/<span class="delwifi[^>]*>.*?<\/span>/, '')
             .replace(/ onfocus="[^"]*"/g, '')
             .replace(/<input /g, '<input readonly tabindex="-1" ');
}


function wireBtRows(){
  document.querySelectorAll('#btsavedlist .delwifi').forEach(function(el){
    el.onclick = function(){ el.closest('.credential').remove(); };
  });

 /*
  document.querySelectorAll('#btsavedlist .btconn').forEach(function(el){
    el.onclick = function(){ btConnectRow(el.closest('.credential')); };
  });
 */ 

  // алиса (И13): тумблер роли — по образцу .wif-role; входной ▶ гасим
  document.querySelectorAll('#btsavedlist .bt-role').forEach(function(r){
    r.onclick = function(){
      const toIn = r.dataset.role !== "in";
      r.dataset.role = toIn ? "in" : "";
      r.title = toIn ? "role: in (source)" : "role: out (consumer)";
      r.classList.toggle("in", toIn);
    //  const conn = r.closest('.credential').querySelector('.btconn');
    //  if(conn) conn.classList.toggle("hidden", toIn);
    };
  });
}

/*
// алиса: tune — клик по цели выбирает её рабочей; редактирования здесь нет
function wireBtTune(){
  document.querySelectorAll('#btsavedlist .credential').forEach(function(row){
    row.onclick = function(){
      if(row.dataset.role === 'in'){ btScanStatus('входная цель выбирается подключением устройства'); return; }
      document.querySelectorAll('#btsavedlist .credential').forEach(function(r){ r.classList.remove('current'); });
      row.classList.add('current');
      const nm = row.querySelector('.btname').textContent.replace(/\|/g,' ').replace(/\t/g,' ').trim();
      websocket.send(`btconn=${row.dataset.mac}|${nm}||`);
      btScanStatus('подключаю: ' + (nm || row.dataset.mac));
    };
  });
}
*/


// поток с сервера: копим записи, рендерим по маркеру конца
function btItemAdd(item){ btSaved.push(item); }

function btListDone(){
  if(window.location.pathname === '/routes.html'){
    const outEl = getId('btsavedlistout');
    const inEl = getId('btsavedlistin');
    let hOut = '', hIn = '';
    btSaved.forEach(function(t){
      const r = t.role || '';
      let row = frozenRow(btRowHTML(t.mac || '', t.name || '', t.label || '', r, !!t.active));
      if(r !== 'in'){
//        row = row.replace(/<\/div>\s*$/, '<span class="btplay" title="сделать выходом по умолчанию">&#9654;</span></div>');
//        row = row.replace(/<\/div>\s*$/, '<span class="btplay" style="align-self:center;font-size:22px;padding:8px 10px;" title="сделать выходом по умолчанию">&#9654;</span></div>');
//       row = row.replace(/<\/div>\s*$/, '<span class="btplay" style="align-self:flex-end;font-size:22px;line-height:22px;padding:0 10px 4px 10px;" title="сделать выходом по умолчанию">&#9654;</span></div>');
        row = row.replace(/<\/div>\s*$/, '<span class="btplay" title="сделать выходом по умолчанию"><svg viewBox="0 0 16 16" width="13" height="13" aria-hidden="true"><path d="M3.5 2.2v11.6L13.6 8z" fill="currentColor"/></svg></span></div>');

    }
      if(r === 'in'){ if(inEl) hIn += row; } else { if(outEl) hOut += row; }
    });
    btSaved = [];
    if(outEl) outEl.innerHTML = hOut || '<div class="plug">выходных целей нет</div>';
    if(inEl) inEl.innerHTML = hIn || '<div class="plug">входных целей нет</div>';
    wireBtPlay();
    return;
  }

  const list = getId('btsavedlist');
  if(!list) return;
  let html = '';
  btSaved.forEach(function(t){ html += btRowHTML(t.mac || '', t.name || '', t.label || '', t.role || '', !!t.active); });
  btSaved = [];
  list.innerHTML = html;
  wireBtRows();
}

function btAddRow(){
  const list = getId('btsavedlist');
  if(!list) return;
  if(list.querySelectorAll('.credential').length >= 10){ btScanStatus('лимит 10 целей'); return; }
  list.insertAdjacentHTML('beforeend', btRowHTML('', '', '', '', false));
  wireBtRows();
  const rows = list.querySelectorAll('.credential');
  const row = rows[rows.length - 1];
  row.scrollIntoView({behavior:'smooth', block:'center'});
  row.querySelector('.btmac').focus();
}

/*
function btConnectRow(row){
  if(!row) return;
  const mac = row.querySelector('.btmac').value.trim().toLowerCase();
  if(!mac) return;
  const roleEl = row.querySelector('.bt-role');
  const role = roleEl ? roleEl.dataset.role : "";
  if(role === "in"){ btScanStatus('входная цель — подключение недоступно (заглушка)'); return; }
  const nm = row.querySelector('.btname').value.replace(/\|/g,' ').replace(/\t/g,' ').trim();
  const lb = row.querySelector('.btlabel').value.replace(/\|/g,' ').replace(/\t/g,' ').trim();
  document.querySelectorAll('#btsavedlist .credential').forEach(function(r){ r.classList.remove('current'); });
  row.classList.add('current');
  websocket.send(`btconn=${mac}|${nm}|${lb}|${role}`);
  btScanStatus('подключаю: ' + (nm || mac));
}
*/


// Save: весь список одной выгрузкой, без ребута; дедуп по mac+role
function submitBtLive(){
  const rows = document.querySelectorAll('#btsavedlist .credential');
  let output = '';
  const seen = [];
  rows.forEach(function(r){
    const mac = r.querySelector('.btmac').value.trim().toLowerCase();
    const nm  = r.querySelector('.btname').value.replace(/\|/g,' ').replace(/\t/g,' ').trim();
    const lb  = r.querySelector('.btlabel').value.replace(/\|/g,' ').replace(/\t/g,' ').trim();
    const rlEl = r.querySelector('.bt-role');
    const rl  = rlEl ? rlEl.dataset.role : "";
    const key = mac + '|' + rl;
    if(!mac || seen.indexOf(key) >= 0) return;   // дедуп mac+role, первый выигрывает
    seen.push(key);
    output += mac + '\t' + nm + '\t' + lb + '\t' + rl + '\n';
  });
  if(output == ''){ btScanStatus('список пуст — сохранять нечего'); return; }
  const file = new File([output], 'tempbt.csv', {type:'text/plain;charset=utf-8', lastModified:new Date().getTime()});
  const container = new DataTransfer();
  container.items.add(file);
  const fi = getId('btfile-upload');
  fi.files = container.files;
  const formData = new FormData();
  formData.append('btfile', fi.files[0]);
  const xhr = new XMLHttpRequest();
  xhr.open('POST', `http://${hostname}/upload?type=bt`, true);
  xhr.send(formData);
  fi.value = '';
  const btn = getId('btsavelist');
  if(btn){ btn.textContent = 'Saved'; setTimeout(function(){ btn.textContent = 'Save'; }, 2000); }
}

// Import: файл уезжает как есть — сервер кладёт его в bt.csv (урок PL-01: type в параметре)
function btImportFile(){
  const fi = getId('btfile-upload');
  if(!fi.files.length) return;
  const formData = new FormData();
  formData.append('btfile', fi.files[0]);
  const xhr = new XMLHttpRequest();
  xhr.open('POST', `http://${hostname}/upload?type=bt`, true);
  xhr.send(formData);
  fi.value = '';
  btListFetched = false;      // сервер перечитает csv — запросим список заново
  setTimeout(btMaybeFetch, 1500);
}

// скан: запуск через основной сокет, результаты приходят как btscanlist
function btScanStart(){
  const btn = getId('btscanBtn');
  if(!btn || btn.classList.contains('scanning')) return;
  if(typeof websocket === 'undefined' || !websocket || websocket.readyState !== 1) return;
  btn.classList.add('scanning');
  btScanStatus('ждём DONE (~12 с)...');
  const box = getId('btscanlist');
  if(box) box.innerHTML = '';
  websocket.send('btscan=1');
  clearTimeout(btScanGuard);

  btScanGuard = setTimeout(function(){
    btn.classList.remove('scanning');
    btScanStatus('скан не завершился — попробуй ещё раз');
  }, 30000);
}

// вызывается из script.js: {'btscanlist':[{mac,name},...]}
function fillBtScanList(list){
  const btn = getId('btscanBtn');
  const st  = getId('btscanStatus');
  const box = getId('btscanlist');
  if(!box) return;
  clearTimeout(btScanGuard);
  if(btn) btn.classList.remove('scanning');
  if(st) st.textContent = (list && list.length) ? ('найдено: ' + list.length) : 'эфир пуст';
  box.innerHTML = '';
  if(!list) return;
  list.forEach(function(dev){
    const li = document.createElement('li');
    li.textContent = (dev.name || '(без имени)') + ' — ' + dev.mac;
//    if(dev.mac === btScanChosen) li.style.background = 'var(--accent-dark,#c8b560)';
    if(dev.mac === btScanChosen) li.classList.add('chosen');

    li.onclick = function(){
      btScanChosen = dev.mac;
      //box.querySelectorAll('li').forEach(function(x){ x.style.background = ''; });
      //li.style.background = 'var(--accent-dark,#c8b560)';
      box.querySelectorAll('li').forEach(function(x){ x.classList.remove('chosen'); });
      li.classList.add('chosen');


      // как pickWifi: есть в сохранённых — скролл к ряду; нет — ряд в хвост
      let target = null;
      document.querySelectorAll('#btsavedlist .credential').forEach(function(r){
        if(r.querySelector('.btmac').value.trim().toLowerCase() === dev.mac.toLowerCase()) target = r;
      });
      if(target){
        target.scrollIntoView({behavior:'smooth', block:'center'});
      }else{
        const sl = getId('btsavedlist');
        if(sl.querySelectorAll('.credential').length >= 10){ btScanStatus('лимит 10 целей'); return; }
        sl.insertAdjacentHTML('beforeend', btRowHTML(dev.mac, dev.name || '', '', '', false));
        wireBtRows();
        const rows = sl.querySelectorAll('.credential');
        rows[rows.length - 1].scrollIntoView({behavior:'smooth', block:'center'});
      }
      btScanStatus('добавлено в список — нажми Save');
    };
    box.appendChild(li);
  });
}

function btScanStatus(text){
  const st = getId('btscanStatus');
  if(st) st.textContent = text;
}

// CONN=1/0 от Wrover: статус «подключаю: …» -> «играет: …» / «не подключился»


// алиса: tune — тап по ▶ выбирает рабочую выходную цель; у входных и wifi ▶ приглушена
function wireBtPlay(){
  document.querySelectorAll('#btsavedlistout .btplay').forEach(function(el){
    el.onclick = function(){
      const row = el.closest('.credential');
      const mac = row.querySelector('.btmac').value.trim();
      if(!mac) return;
      const nm = row.querySelector('.btname').value;
      document.querySelectorAll('#btsavedlistout .credential').forEach(function(r){ r.classList.remove('current'); });
      row.classList.add('current');
      websocket.send(`btconn=${mac}|${nm}||`);
      btScanStatus('подключаю: ' + (nm || mac));
    };
  });
}

function btConnState(ok){
  const row = document.querySelector('#btsavedlistout .credential.current');
  if(!row) return;
  const nmEl = row.querySelector('.btname');
  const macEl = row.querySelector('.btmac');
  const nm = nmEl ? nmEl.value : '';
  const mac = macEl ? macEl.value : '';
  btScanStatus(ok ? ('играет: ' + (nm || mac))
                  : ('не подключился: ' + (nm || mac) + ' — проверь колонку'));
}


// алиса: wifi out — ретрансляторы из wifi.csv, ▶ выбирает рабочий повторитель
function handleWiFiDataRoutes(fileData){
  const list = getId('wifirptlist');
  if(!list) return;
  let html = '', idx = 0;
  if(fileData){
    fileData.split('\n').forEach(function(line){
      const p = line.split('\t');
      if(p.length >= 2 && p[0].trim() !== '' && (p[3]||'').trim() === 'rpt'){
        let row = frozenRow(wifiRowHTML(idx++, p[0].trim(), p[1].trim(), (p[2]||'').trim(), 'rpt'));
        row = row.replace(/<\/div>\s*$/, '<span class="btplay" title="сделать выходом по умолчанию"><svg viewBox="0 0 16 16" width="13" height="13" aria-hidden="true"><path d="M3.5 2.2v11.6L13.6 8z" fill="currentColor"/></svg></span></div>');
        html += row;
      }
    });
  }
  list.innerHTML = html || '<div class="plug">ретрансляторов в wifi.csv нет — роль rpt ставится в настройках wifi</div>';
  wireWifiPlay();
}


// алиса: тап по ▶ в wifi out — выбирает повторитель и просит прошивку переключиться
function wireWifiPlay(){
  document.querySelectorAll('#wifirptlist .btplay').forEach(function(el){
    el.onclick = function(){
      const row = el.closest('.credential');
      const ssid = row.querySelector('input[name="ssid"]').value.trim();
      if(!ssid) return;
      const lb = row.querySelector('input[id^="label"]').value.trim();
      document.querySelectorAll('#wifirptlist .credential').forEach(function(r){ r.classList.remove('current'); });
      row.classList.add('current');
      websocket.send(`wifiout=${ssid}|${lb}||`);
      wifiOutStatus('подключаю: ' + (lb || ssid));
    };
  });
}

function wifiOutStatus(text){
  const st = getId('wifioutStatus');
  if(st) st.textContent = text;
}




// ============================================================
// алиса (И8): быстрые кнопки вход/выход в шапке плеера.
// Кнопки — чистые переключатели, значения маршрута показывает
// только состояние (бейджи — этап И12). routeUpdate живёт здесь,
// routes.js больше не загружается, а onMessage его уже зовёт.
// ============================================================
var routeState = { source: -1, sink: -1 };
var qSinkWant  = -1;              // отложенный setsink=1: BT -> BT_OUT невозможно напрямую

// алиса: hash страницы tune -> id секции; тройки вход/выход
const ANCHOR_MAP = { rd_in:'group_rd_in', sd_in:'group_sd_in', bt_in:'group_bt_in',
                     local_out:'group_local_out', bt_out:'group_bt_out', wifi_out:'group_wifi_out' };
const SRC_SEC = ['group_rd_in','group_sd_in','group_bt_in'];
const SNK_SEC = ['group_local_out','group_bt_out','group_wifi_out'];

function routeUpdate(rt){
  if(!rt) return;
  routeState.source = rt.source;
  routeState.sink   = rt.sink;
  bgRender();

  /*
    if(window.location.pathname === '/routes.html' && getId('navin')){
    const navin = getId('navin');
    const visIn = !navin.classList.contains('hidden');
    const secId = visIn ? SRC_SEC[routeState.source] : SNK_SEC[routeState.sink];
    document.querySelectorAll(`#${visIn ? 'navin' : 'navout'} .navitem`).forEach(function(n){
      n.classList.toggle('active', n.dataset.target === secId);
    });
  }
*/

const SRC_SEC = ['group_rd_in','group_sd_in','group_bt_in'];
const SNK_SEC = ['group_local_out','group_bt_out','group_wifi_out'];

  // двухшаговый BT -> BT_OUT: источник уже увели с BT — доотправляем потребителя
  if(qSinkWant >= 0 && routeState.source !== 2){
    const want = qSinkWant;  qSinkWant = -1;
    websocket.send('setsink=' + want);
  }
}

function quickIn(){
  if(routeState.source < 0) return;              // маршрут ещё не приходил — ждём
  let next = (routeState.source + 1) % 3;        // 0 радио, 1 SD, 2 BT
  // BT-приём невозможен, пока потребитель — BT_OUT:
  // пропускаем BT, кольцо замыкается сразу на RD (зеркало двухшагового quickOut)
  if(next === 2 && routeState.sink === 1) next = 0;
  websocket.send('setsource=' + next);
}

function quickOut(){
  if(routeState.sink < 0) return;
  const next = (routeState.sink + 1) % 2;        // 0 локально, 1 BT_OUT
  if(next === 1 && routeState.source === 2){
    qSinkWant = 1;                               // BT×BT_OUT невозможно — сначала источник
    websocket.send('setsource=0');
    return;
  }
  websocket.send('setsink=' + next);
}

// алиса (И12): тап по бейджу источника — навигация, не переключение

function badgeTapSource(){
  if(routeState.source === 2){ window.location.href = `http://${hostname}/routes.html#bt_in`; return; }
  if(routeState.source === 1){ window.location.href = `http://${hostname}/routes.html#sd_in`; return; }
  window.location.href = `http://${hostname}/routes.html#rd_in`;
}
function badgeTapSink(){
  if(routeState.sink === 1){ window.location.href = `http://${hostname}/routes.html#bt_out`; return; }
  if(routeState.sink === 2){ window.location.href = `http://${hostname}/routes.html#wifi_out`; return; }
  window.location.href = `http://${hostname}/routes.html#local_out`;
}






const BG_SRC  = ['RD', 'SD', 'BT'];
//const BG_SINK = ['LOCAL', 'BT OUT'];
const BG_SINK = ['LOCAL', 'BT', 'WIFI'];

function bgFlash(el){
  el.classList.remove('flash');
  void el.offsetWidth;                       // перезапуск анимации
  el.classList.add('flash');
}

function bgRender(){
  const sb = getId('bgsrc');
  if(sb && routeState.source >= 0){
    const v = BG_SRC[routeState.source];
    if(sb.textContent !== v){ sb.textContent = v; bgFlash(sb); }
  }
  const ob = getId('bgsink');
  if(ob && routeState.sink >= 0){
    const v = BG_SINK[routeState.sink];
    if(ob.textContent !== v){ ob.textContent = v; bgFlash(ob); }
  }
}





// алиса: слушатели BT-панели — вызывается из веток настроек и AP-режима
function wireBtPanel(){
  const bta = getId("btadd");      if(bta) bta.onclick = btAddRow;
  const bs  = getId("btscanBtn");  if(bs)  bs.onclick = btScanStart;
  const bsv = getId("btsavelist"); if(bsv) bsv.onclick = submitBtLive;
  const btf = getId("btfile-upload"); if(btf) btf.addEventListener("change", btImportFile);
}

// алиса: якорь = окно. Один блок на экране, навигация — переключатель.
function applyAnchor(secId){
  document.querySelectorAll('#settingscontent section').forEach(function(s){ s.classList.add('hidden'); });
  const sec = getId(secId);
  if(sec) sec.classList.remove('hidden');
  document.querySelectorAll('.navitem').forEach(function(n){ n.classList.toggle('active', n.dataset.target === secId); });
  const navin = getId('navin');                       // алиса: на tune группа следует за якорем
  if(navin){
    const dir = secId.indexOf('_out') >= 0 ? 'out' : 'in';
    navin.classList.toggle('hidden', dir === 'out');
    const navout = getId('navout');
    if(navout) navout.classList.toggle('hidden', dir !== 'out');
    document.querySelectorAll('.navdiritem').forEach(function(t){ t.classList.toggle('active', t.dataset.dir === dir); });
  }
    // алиса: hash в адресной строке всегда соответствует текущему разделу
  history.replaceState(null, '', '#' + secId.replace('group_',''));
  window.scrollTo({ top: 0 });
}

function anchorRefresh(){
  const nav = document.querySelector('.navitem.active');
  if(nav) applyAnchor(nav.dataset.target);
}

/*
function wireRoutesPanel(){
  const fo = getId('btfout'), fi = getId('btfin'), ft = getId('btfilter');
  const setF = function(role){
    tuneRole = role;
    if(fo) fo.classList.toggle('on', role === '');
    if(fi) fi.classList.toggle('on', role === 'in');
    if(ft) ft.textContent = role === 'in' ? 'фильтр: приёмники (in)' : 'фильтр: потребители (out)';
    btListFetched = false;
    btMaybeFetch();
  };
  if(fo) fo.onclick = function(){ setF(''); };
  if(fi) fi.onclick = function(){ setF('in'); };
  setF(tuneRole);
}
*/

function playItem(target){
  const item = target.attr('attr-id');
  setCurrentItem(item)
  websocket.send(`play=${item}`);
}
function hideSpinner(){
  getId("progress").classList.add("hidden");
  getId("content").classList.remove("hidden");
}
function changeMode(el){
  const cmd = el.dataset.command;
  //setPlaylistMod();
  el.classList.add('hidden');
  if(cmd=='web') getId('modesd').classList.remove('hidden');
  else getId('modeweb').classList.remove('hidden');
  websocket.send("newmode="+(cmd=="web"?0:1));
}



function previewInfo(text, url='', error=false){
  const previewinfo=getId('previewinfo');
  previewinfo.classList.remove('error');
  if(url!='') previewinfo.innerHTML=`${text} <a href="${url}" target="_blank">${url}</a>`;
  else previewinfo.innerHTML=`${text}`;
  if(error) previewinfo.classList.add('error');
}
const PREVIEW_TIMEOUT = 4000;
function playPreview(root) {
  const streamUrl=root.getElementsByClassName('pleurl')[0].value;
  if(root.hasClass('active')){ root.classList.remove('active'); audiopreview.pause(); previewInfo('Stop playback:', streamUrl); return; }
  classEach('pleitem', function(el){ el.classList.remove('active') });
  if(streamUrl=='' || !audiopreview) { previewInfo("No streams available.", '', true); return; }
  previewInfo('Attempting to play:', streamUrl);
  audiopreview.src = streamUrl;
  audiopreview.load();
  let isTimeout = false;
  const timeout = setTimeout(() => { isTimeout = true; previewInfo("Connection timeout", streamUrl, true); root.classList.remove('active'); audiopreview.pause(); audiopreview.src = ''; return; }, PREVIEW_TIMEOUT);
  const onCanPlay = () => { if (!isTimeout) { clearTimeout(timeout); previewInfo('Playback', streamUrl); root.classList.add('active'); audiopreview.play().catch(err => { previewInfo("Playback error:", streamUrl, true); root.classList.remove('active'); return; }); }  };
  const onError = () => { if (!isTimeout) { clearTimeout(timeout); root.classList.remove('active'); previewInfo("Error loading stream:", streamUrl, true); audiopreview.src = ''; return; } };
  audiopreview.addEventListener("canplay", onCanPlay, { once: true });
  audiopreview.addEventListener("error", onError, { once: true });
}

function continueLoading(mode){
  if(typeof mode === 'undefined') return;
  if(mode=="player"){
    const plmt = localStorage.getItem("playlistmod");
    if(plmt)
      playlistmod = plmt;
    else
      localStorage.setItem("playlistmod", playlistmod);
    
    const pathname = window.location.pathname;
    if(['/','/index.html'].includes(pathname)){
      document.title = `${yoTitle} - Player`;
      fetch(`player.html?${yoVersion}`).then(response => response.text()).then(player => { 
        getId('content').classList.add('idx');
        getId('content').innerHTML = player; 
        fetch('logo.svg').then(response => response.text()).then(svg => { 
          getId('logo').innerHTML = svg;
          hideSpinner();
          audiopreview=getId('audiopreview');
        });
        //getId("version").innerText=` | v${yoVersion}`;
        setVersionText();

        document.querySelectorAll('input[type="range"]').forEach(sl => { fillSlider(sl); });
        websocket.send('getindex=1');
        //generatePlaylist(`http://${hostname}/data/playlist.csv`+"?"+new Date().getTime());
      });
    }
    if(pathname=='/settings.html'){
      document.title = `${yoTitle} - Settings`;
      fetch(`options.html?${yoVersion}`).then(response => response.text()).then(options => {
        getId('content').innerHTML = options; 

        const wifu = getId("file-upload");
        if(wifu) wifu.addEventListener("change", wifiImportFile);

        fetch('logo.svg').then(response => response.text()).then(svg => { 
          getId('logo').innerHTML = svg;
          hideSpinner();
        });
        //getId("version").innerText=` | v${yoVersion}`;
        setVersionText();

        document.querySelectorAll('input[type="range"]').forEach(sl => { fillSlider(sl); });
        websocket.send('getsystem=1');
        websocket.send('getscreen=1');
        websocket.send('gettimezone=1');
        websocket.send('getweather=1');
        websocket.send('getcontrols=1');
        getWiFi(`http://${hostname}/data/wifi.csv`+"?"+new Date().getTime());
        websocket.send('getactive=1');

        // алиса (И13): BT-панель — список целей и последний скан
        btListFetched = false;
        btMaybeFetch();
        if(typeof websocket !== 'undefined' && websocket && websocket.readyState === 1)
          websocket.send('getbtscan=1');
        wireBtPanel();

        const firstNav = document.querySelector('.navitem');
        if(firstNav) applyAnchor(firstNav.dataset.target);
        
        /*алиса: страница настроек открыта — просим прошивку поставить паузу*/
        websocket.send('setts=OPEN');
        window.addEventListener('pagehide', function(){
          if(websocket && websocket.readyState===1) websocket.send('setts=CLOSE');
        });

        classEach("reset", function(el){ el.innerHTML='<svg viewBox="0 0 16 16" class="fill"><path d="M8 3v5a36.973 36.973 0 0 1-2.324-1.166A44.09 44.09 0 0 1 3.417 5.5a52.149 52.149 0 0 1 2.26-1.32A43.18 43.18 0 0 1 8 3z"/><path d="M7 5v1h4.5C12.894 6 14 7.106 14 8.5S12.894 11 11.5 11H1v1h10.5c1.93 0 3.5-1.57 3.5-3.5S13.43 5 11.5 5h-4z"/></svg>'; });
      });
    }
    if(pathname=='/update.html'){
      document.title = `${yoTitle} - Update`;
      fetch(`updform.html?${yoVersion}`).then(response => response.text()).then(updform => {
        getId('content').classList.add('upd');
        getId('content').innerHTML = updform; 
        fetch('logo.svg').then(response => response.text()).then(svg => { 
          getId('logo').innerHTML = svg;
          hideSpinner();
        });
        //getId("version").innerText=` | v${yoVersion}`;
        setVersionText();    

      });
    }
    if(pathname=='/ir.html'){
      document.title = `${yoTitle} - IR Recorder`;
      fetch(`irrecord.html?${yoVersion}`).then(response => response.text()).then(ircontent => {
        getId('content').innerHTML = ircontent;
        loadCSS(`ir.css?${yoVersion}`);
        loadJS(`ir.js?${yoVersion}`, () => {
          fetch('logo.svg').then(response => response.text()).then(svg => { 
            getId('logo').innerHTML = svg;
            initControls();
            hideSpinner();
          });
        });
        //getId("version").innerText=` | v${yoVersion}`;
        setVersionText();
      });
    }

if(pathname=='/routes.html'){
  document.title = `${yoTitle} - Tune`;
  fetch(`routesfrm.html?${yoVersion}`).then(response => response.text()).then(rtcontent => {
    //getId('content').classList.add('idx');
    getId('content').classList.add('tune');


    getId('content').innerHTML = rtcontent;
    fetch('logo.svg').then(response => response.text()).then(svg => {
      getId('logo').innerHTML = svg;
      hideSpinner();
    });
    setVersionText();
    document.querySelectorAll('input[type="range"]').forEach(sl => { fillSlider(sl); });
    const h = (window.location.hash || '#local_out').slice(1);
    applyAnchor(ANCHOR_MAP[h] || 'group_local_out');
    const rdb = getId('rded'), sdb = getId('sded');

//    if(rdb) rdb.onclick = function(){ window.location.href = `http://${hostname}/?pleditor=1`; };
//    if(sdb) sdb.onclick = function(){ window.location.href = `http://${hostname}/?pleditor=1`; };
//    if(rdb) rdb.onclick = function(){ window.location.href = `http://${hostname}/#pleditor=1`; };
//    if(sdb) sdb.onclick = function(){ window.location.href = `http://${hostname}/#pleditor=1`; };
    if(rdb) rdb.onclick = function(){
      localStorage.setItem('pleditorReturn', window.location.hash || '#rd_in');
      window.location.href = `http://${hostname}/#pleditor=1`;
    };
    if(sdb) sdb.onclick = function(){
      localStorage.setItem('pleditorReturn', window.location.hash || '#sd_in');
      window.location.href = `http://${hostname}/#pleditor=1`;
    };


    btListFetched = false;
    btMaybeFetch();
    getWiFi(`http://${hostname}/data/wifi.csv` + "?" + new Date().getTime());
    websocket.send('getindex=1');
    websocket.send('setts=OPEN');
    window.addEventListener('pagehide', function(){
      if(websocket && websocket.readyState===1) websocket.send('setts=CLOSE');
    });
  });
}
        // алиса (И13): ветка routes.html удалена — BT теперь на странице настроек


  }else{ // AP mode
    fetch(`options.html?${yoVersion}`).then(response => response.text()).then(options => {
      getId('content').innerHTML = options; 

      const wifu = getId("file-upload");
      if(wifu) wifu.addEventListener("change", wifiImportFile);
      
      fetch('logo.svg').then(response => response.text()).then(svg => { 
        getId('logo').innerHTML = svg;
        hideSpinner();
      });
      //getId("version").innerText=` | v${yoVersion}`;
      setVersionText();

      getWiFi(`http://${hostname}/data/wifi.csv`+"?"+new Date().getTime());
      websocket.send('getactive=1');

        // алиса (И13): BT не зависит от Wi-Fi — панель доступна и в AP-режиме
        btListFetched = false;
        btMaybeFetch();
        if(typeof websocket !== 'undefined' && websocket && websocket.readyState === 1)
          websocket.send('getbtscan=1');
        wireBtPanel();

    });
  }
  if(loaded) return;
  document.body.addEventListener('click', (event) => {
     window.addEventListener('popstate', () => { continueLoading(playMode); });


    let target = event.target.closest('div, span, li');
    if(!target) return;
    if(target.classList.contains("knob")) target = target.parentElement;
    if(target.classList.contains("snfknob")) target = target.parentElement;
    if(target.parentElement.classList.contains("play")){ playItem(target.parentElement); return; }
    
    if(target.classList.contains("navdiritem")){
      applyAnchor(target.dataset.dir === 'in' ? 'group_rd_in' : 'group_local_out');
      return;
    }

    //if(target.classList.contains("navitem")) { getId(target.dataset.target).scrollIntoView({ behavior: 'smooth' }); return; }
    if(target.classList.contains("navitem")) {
      if(getId('settingscontent')){ applyAnchor(target.dataset.target); return; }
      getId(target.dataset.target).scrollIntoView({ behavior: 'smooth' });
      return;
    }

    if(target.classList.contains("reset")) { websocket.send("reset="+target.dataset.name); return; }
    if(target.classList.contains("done")) { window.location.href=`http://${hostname}/`; return; }
    if(target.id == "wifiadd") { wifiAddRow(); return; }

    let command = target.dataset.command;
    if (command){
      if(target.classList.contains("local")){
        switch(command){
          case "toggle": toggleTarget(target, target.dataset.target); break;
         // case "settings": window.location.href=`http://${hostname}/settings.html`; break;
          case "settings": if(websocket && websocket.readyState===1) websocket.send('setts=OPEN'); window.location.href=`http://${hostname}/settings.html`; break;

          //case "routes": window.location.href=`http://${hostname}/routes.html`; break;
          //case "routes": history.pushState({}, '', '/routes.html'); continueLoading(playMode); break;

          // алиса (И13): страница routes снята с входов — функционал переехал в Settings#bt

          case "plimport": break;
          case "plexport": window.open(`http://${hostname}/data/playlist.csv`); break;
          case "pladd": plAdd(); break;
          case "pldel": plRemove(); break;
          case "plsubmit": submitPlaylist(); break;
          case "fwupdate": window.location.href=`http://${hostname}/update.html`; break;
          case "webboard": window.location.href=`http://${hostname}/webboard`; break;
          case "setupir": window.location.href=`http://${hostname}/ir.html`; break;
          case "applyweather":
            let key=getId("wkey").value;
            if(key!=""){
              websocket.send("lat="+getId("wlat").value);
              websocket.send("lon="+getId("wlon").value);
              websocket.send("key="+key);
            }
            break;
          case "applytz": applyTZ(); break;

          case "btexport": window.open(`http://${hostname}/data/bt.csv`+"?"+new Date().getTime()); break;
          case "btimport": getId("btfile-upload").click(); break;

//case "qsrc": quickSource(); break;
//case "qsink": quickSink(); break;
          case "qin": quickIn(); break;
          case "qout": quickOut(); break;
/*
case "mute": {
            const v = Number(getId('volume').value) || 0;
            if(v > 0){
              window.muteVol = v;
              websocket.send('volume=0');
              target.classList.add('active');
            }else{
              websocket.send('volume=' + (window.muteVol || 196));
              target.classList.remove('active');
            }
            break;
          }
*/
          case "mute": {
            const mb = getId('mutebutton');
            const now = mb.classList.contains('active');
            websocket.send('mute=' + (now ? 0 : 1));
            mb.classList.toggle('active', !now);
            break;
          }




          case "bgsrc": badgeTapSource(); break;
          case "bgout": badgeTapSink(); break;


          case "wifiexport": window.open(`http://${hostname}/data/wifi.csv`+"?"+new Date().getTime()); break;
          case "wifiimport": getId("file-upload").click(); break;
//          case "wifiupload": submitWiFi(); break;
          case "wifiupload": websocket.send("wifireboot=1"); submitWiFi(); break;
         case "wifisave": submitWiFiLive(); break;


   /*         
          case "btsave":
            //алиса: "имя|лейбл"; '|' в значениях запрещаем на клиенте — это разделитель
            websocket.send(`setbt=${getId("btname").value.replace(/\|/g," ")}|${getId("btlabel").value.replace(/\|/g," ")}`);
            break;
*/
          // алиса (И13): одиночная цель со старой панели удалена — список живёт в bt.csv 

          case "reboot": websocket.send("reboot=1"); rebootSystem('Rebooting...'); break;
          case "format": websocket.send("format=1"); rebootSystem('Format SPIFFS. Rebooting...'); break;
          case "reset":  websocket.send("reset=1");  rebootSystem('Reset settings. Rebooting...'); break;

          case "rebootmdns": websocket.send(`mdnsname=${getId('mdns').value}`); websocket.send("rebootmdns=1"); break;
          default: break;
        }
      }else{
        if(target.classList.contains("checkbox")) checkboxClick(target, command);
       // if(target.classList.contains("cmdbutton")) { websocket.send(`${command}=1`); }

       //поставить спиннер на время сканирования и загасить выпадающий писок
        if(target.classList.contains("cmdbutton")) {
            if(command=="wifiscan"){
                target.classList.add("scanning");
                const sel = getId("wifiscanlist");
                if(sel) sel.classList.add("scanning");
                setTimeout(function(){ target.classList.remove("scanning"); }, 15000);
            }
        websocket.send(`${command}=1`);
        }

    
        
        if(target.classList.contains("modeitem")) changeMode(target);
        if(target.hasClass("pleplay")) playPreview(target.parentElement);
        if(target.classList.contains("play")){
          const item = target.attr('attr-id');
          setCurrentItem(item)
          websocket.send(`${command}=${item}`);
        }
      }
      event.preventDefault(); event.stopPropagation();
    }
  });
  document.body.addEventListener('input', (event) => {
    let target = event.target;
    let command = target.dataset.command;
    if (!command) { command = target.parentElement.dataset.command; target = target.parentElement; }
    if (command) {
      if(target.classList.contains("local")){
        switch(command){
          case "plselect": let ch=target.checked; classEach('plcb', function(el){ el.checked=ch; });
          default: break;
        };
        return;
      }
      if(target.type==='range') sliderInput(target, command);  //<-- range
      else websocket.send(`${command}=${target.value}`);       //<-- other
      event.preventDefault(); event.stopPropagation();
    }
  });
  document.body.addEventListener('mousewheel', (event) => {
    const target = event.target;
    if(target.type==='range'){
      const command = target.dataset.command;
      target.valueAsNumber += event.deltaY>0?-1:1;
      if (command) {
        sliderInput(target, command);
      }
    }
  });
}
/** UPDATE **/
var uploadWithError = false;
function doUpdate(el) {
  let binfile = getId('binfile').files[0];
  if(binfile){
    getId('updateform').attr('class','hidden');
    getId("updateprogress").value = 0;
    getId('updateprogress').hidden=false;
    getId('update_cancel_button').hidden=true;
    var formData = new FormData();
    formData.append("updatetarget", getId('uploadtype1').checked?"firmware":"spiffs");
    formData.append("update", binfile);
    var xhr = new XMLHttpRequest();
    uploadWithError = false;
    xhr.onreadystatechange = function() {
      if (xhr.readyState == XMLHttpRequest.DONE) {
        if(xhr.responseText!="OK"){
          getId("uploadstatus").innerHTML = xhr.responseText;
          uploadWithError=true;
        }
      }
    }
    xhr.upload.addEventListener("progress", progressHandler, false);
    xhr.addEventListener("load", completeHandler, false);
    xhr.addEventListener("error", errorHandler, false);
    xhr.addEventListener("abort", abortHandler, false);
    xhr.open("POST",`http://${hostname}/update`,true);
    xhr.send(formData);
  }else{
    alert('Choose something first');
  }
}
function progressHandler(event) {
  var percent = (event.loaded / event.total) * 100;
  getId("uploadstatus").innerHTML = Math.round(percent) + "%&nbsp;&nbsp;uploaded&nbsp;&nbsp;|&nbsp;&nbsp;please wait...";
  getId("updateprogress").value = Math.round(percent);
  if (percent >= 100) {
    getId("uploadstatus").innerHTML = "Please wait, writing file to filesystem";
  }
}
var tickcount=0;
function rebootingProgress(){
  getId("updateprogress").value = Math.round(tickcount/7);
  tickcount+=14;
  if(tickcount>700){
    location.href=`http://${hostname}/`;
  }else{
    setTimeout(rebootingProgress, 200);
  }
}
function completeHandler(event) {
  if(uploadWithError) return;
  getId("uploadstatus").innerHTML = "Upload Complete, rebooting...";
  rebootingProgress();
}
function errorHandler(event) {
  getId('updateform').attr('class','');
  getId('updateprogress').hidden=true;
  getId("updateprogress").value = 0;
  getId("status").innerHTML = "Upload Failed";
}
function abortHandler(event) {
  getId('updateform').attr('class','');
  getId('updateprogress').hidden=true;
  getId("updateprogress").value = 0;
  getId("status").innerHTML = "inUpload Aborted";
}
/** UPDATE **/
