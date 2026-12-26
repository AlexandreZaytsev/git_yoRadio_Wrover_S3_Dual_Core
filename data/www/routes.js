// Этап 9, шаг 3 + Б1: страница маршрутов и BT-менеджер.
// источники: 0=RADIO, 1=SD, 2=BT(приём); потребители: 0=LOCAL, 1=BT_OUT

var routeState = { source: -1, sink: -1 };
var routeTimer = null;

var btListFetched = false;   // getbtlist отправлен один раз
var btSaved = [];            // собирается из потока btitem, рендер на btend
var btScanChosen = null;     // подсветка выбора между сканами
var btScanGuard = null;

function btMaybeFetch(){
  if(btListFetched) return;
  if(typeof websocket !== 'undefined' && websocket && websocket.readyState === 1){
    websocket.send('getbtlist=1');
    btListFetched = true;
  }
}

function routesInit(){
  if(routeTimer) clearInterval(routeTimer);
  document.querySelectorAll('#routetable td.rcell').forEach(function(cell){
    cell.addEventListener('click', routeCellClick);
  });

  document.getElementById('btadd').addEventListener('click', btAddRow);
  document.getElementById('btscanBtn').addEventListener('click', btScanStart);
  document.getElementById('btsavelist').addEventListener('click', submitBtLive);
  document.getElementById('btfile-upload').addEventListener('change', btImportFile);
  document.querySelector('[data-command="btexport"]').addEventListener('click', function(){
    window.open(`http://${hostname}/data/bt.csv`+"?"+new Date().getTime());
  });

  routeTimer = setInterval(routePoll, 2000);
  routePoll();
  btListFetched = false;   // повторный заход на страницу — список запрашиваем заново
  btMaybeFetch();

    if(typeof websocket !== 'undefined' && websocket && websocket.readyState === 1)
    websocket.send('getbtscan=1');

  
}

/*
function routePoll(){
  btMaybeFetch();
  if(typeof websocket !== 'undefined' && websocket && websocket.readyState === 1){
    websocket.send('getroute=1');
  }
}
*/
var btWsWasDown = false;
function routePoll(){
  const ws = (typeof websocket !== 'undefined') ? websocket : null;
  if(ws && ws.readyState === 1){
    if(btWsWasDown){                 // сокет переподключился — перезапрашиваем всё
      btWsWasDown = false;
      btListFetched = false;
      ws.send('getbtscan=1');
    }
    btMaybeFetch();
    ws.send('getroute=1');
  } else {
    btWsWasDown = true;
  }
}



function routeUpdate(state){
  if(typeof state === 'undefined' || state === null) return;
  routeState.source = state.source;
  routeState.sink   = state.sink;
  routeRender();
}

function routeCellClick(){
  const cell = this;
  if(cell.classList.contains('disabled')){
    routeNote('Bluetooth-прием и Bluetooth-выдача одновременно невозможны.');
    return;
  }
  // порядок важен: сначала потребитель, потом источник — иначе середина
  // перехода (BT + BT_OUT) упрётся в валидацию
  websocket.send('setsink='   + cell.dataset.sink);
  websocket.send('setsource=' + cell.dataset.src);
  routeState.source = +cell.dataset.src;
  routeState.sink   = +cell.dataset.sink;
  routeRender();
  setTimeout(routePoll, 1200);
}

function routeNote(text){
  getId('routenote').innerHTML = text;
  setTimeout(function(){ getId('routenote').innerHTML = ''; }, 3000);
}

function routeRender(){
  document.querySelectorAll('#routetable td.rcell').forEach(function(cell){
    cell.classList.toggle('active',
      (+cell.dataset.src === routeState.source) && (+cell.dataset.sink === routeState.sink));
  });
}

routesInit();

// ============================================================
// алиса (Б1): BT-менеджер — сохранённые цели в стиле wifi-группы.
// bt.csv на S3 — источник истины. Ряды редактируются локально;
// Save перезаливает весь список (tempbt.csv через /upload, без ребута);
// Подключить (▶) делает цель активной (Б2 добавит реальный коннект по MAC).
// ============================================================

function btRowHTML(mac, name, label, active){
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
      <input type="text" class="textinput btlabel" value="${quoteattr(label)}" maxlength="15" placeholder="Короткое имя" autocomplete="off" />
    </div>
    <span class="btconn fb tool" title="Подключить">&#9658;</span>
    <span class="delwifi fb tool" title="Убрать цель">&#10005;</span>
  </div>`;
}

function wireBtRows(){
  document.querySelectorAll('#btsavedlist .delwifi').forEach(function(el){
    el.onclick = function(){ el.closest('.credential').remove(); };
  });
  document.querySelectorAll('#btsavedlist .btconn').forEach(function(el){
    el.onclick = function(){ btConnectRow(el.closest('.credential')); };
  });
}

// поток с сервера: копим записи, рендерим по маркеру конца
function btItemAdd(item){ btSaved.push(item); }
function btListDone(){
  const list = getId('btsavedlist');
  if(!list) return;
  let html = '';
  btSaved.forEach(function(t){
    html += btRowHTML(t.mac || '', t.name || '', t.label || '', !!t.active);
  });
  btSaved = [];
  list.innerHTML = html;
  wireBtRows();
}

function btAddRow(){
  const list = getId('btsavedlist');
  if(!list) return;
  if(list.querySelectorAll('.credential').length >= 10){ btScanStatus('лимит 10 целей'); return; }
  list.insertAdjacentHTML('beforeend', btRowHTML('', '', '', false));
  wireBtRows();
  const rows = list.querySelectorAll('.credential');
  const row = rows[rows.length - 1];
  row.scrollIntoView({behavior:'smooth', block:'center'});
  row.querySelector('.btmac').focus();
}

function btConnectRow(row){
  if(!row) return;
  const mac = row.querySelector('.btmac').value.trim().toLowerCase();
  if(!mac) return;
  const nm = row.querySelector('.btname').value.replace(/\|/g,' ').replace(/\t/g,' ').trim();
  const lb = row.querySelector('.btlabel').value.replace(/\|/g,' ').replace(/\t/g,' ').trim();
  document.querySelectorAll('#btsavedlist .credential').forEach(function(r){ r.classList.remove('current'); });
  row.classList.add('current');
  websocket.send(`btconn=${mac}|${nm}|${lb}`);
  btScanStatus('подключаю: ' + (nm || mac));
}

// Save: весь список одной выгрузкой (как submitWiFiLive), без ребута
function submitBtLive(){
  const rows = document.querySelectorAll('#btsavedlist .credential');
  let output = '';
  const seen = [];
  rows.forEach(function(r){
    const mac = r.querySelector('.btmac').value.trim().toLowerCase();
    const nm  = r.querySelector('.btname').value.replace(/\|/g,' ').replace(/\t/g,' ').trim();
    const lb  = r.querySelector('.btlabel').value.replace(/\|/g,' ').replace(/\t/g,' ').trim();
    if(!mac || seen.indexOf(mac) >= 0) return;   // дедуп по MAC, первый выигрывает
    seen.push(mac);
    output += mac + '\t' + nm + (lb ? ('\t' + lb) : '') + '\n';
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
  xhr.open('POST', `http://${hostname}/upload`, true);
  xhr.send(formData);
  fi.value = '';
  const btn = getId('btsavelist');
  if(btn){ btn.textContent = 'Saved'; setTimeout(function(){ btn.textContent = 'Save'; }, 2000); }
}

// Import: выбранный файл уезжает как есть — сервер кладёт его в bt.csv
function btImportFile(){
  const fi = getId('btfile-upload');
  if(!fi.files.length) return;
  const formData = new FormData();
  formData.append('btfile', fi.files[0]);
  const xhr = new XMLHttpRequest();
  xhr.open('POST', `http://${hostname}/upload`, true);
  xhr.send(formData);
  fi.value = '';
  btListFetched = false;      // после записи сервер перечитает csv — запросим заново
  setTimeout(btMaybeFetch, 1500);
}

// скан: запуск через основной сокет, результаты приходят как btscanlist
function btScanStart(){
  const btn = getId('btscanBtn');
  if(!btn || btn.classList.contains('scanning')) return;
  if(typeof websocket === 'undefined' || !websocket || websocket.readyState !== 1) return;
  btn.classList.add('scanning');
  btn.textContent = 'Сканирую...';
  btScanStatus('ждём DONE (~12 с)...');
  const box = getId('btscanlist');
  if(box) box.innerHTML = '';
  websocket.send('btscan=1');
  clearTimeout(btScanGuard);
  btScanGuard = setTimeout(function(){
    btn.classList.remove('scanning');
    btn.textContent = 'Сканировать эфир';
    btScanStatus('скан не завершился — попробуй ещё раз');
  }, 18000);
}

// вызывается из script.js: {'btscanlist':[{mac,name},...]}
function fillBtScanList(list){
  const btn = getId('btscanBtn');
  const st  = getId('btscanStatus');
  const box = getId('btscanlist');
  if(!box) return;
  clearTimeout(btScanGuard);
  if(btn){ btn.classList.remove('scanning'); btn.textContent = 'Сканировать эфир'; }
  if(st) st.textContent = (list && list.length) ? ('найдено: ' + list.length) : 'эфир пуст';
  box.innerHTML = '';
  if(!list) return;
  list.forEach(function(dev){
    const li = document.createElement('li');
    li.textContent = (dev.name || '(без имени)') + ' — ' + dev.mac;
    if(dev.mac === btScanChosen) li.style.background = 'var(--accent-dark,#c8b560)';
    li.onclick = function(){
      btScanChosen = dev.mac;
      box.querySelectorAll('li').forEach(function(x){ x.style.background = ''; });
      li.style.background = 'var(--accent-dark,#c8b560)';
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
        sl.insertAdjacentHTML('beforeend', btRowHTML(dev.mac, dev.name || '', '', false));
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

// вызывается из script.js при разборе CONN=1/0 от Wrover:
// подключение к цели состоялось — статус «подключаю: …» меняется на «играет: …»
function btConnState(ok){
  const row = document.querySelector('#btsavedlist .credential.current');
  if(!row) return;
  const nm  = row.querySelector('.btname').value.trim();
  const mac = row.querySelector('.btmac').value.trim();
  btScanStatus(ok ? ('играет: ' + (nm || mac))
                  : ('не подключился: ' + (nm || mac) + ' — проверь колонку'));
}