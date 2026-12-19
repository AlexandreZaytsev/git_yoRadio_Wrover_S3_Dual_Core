// Этап 9, шаг 3: страница маршрутов (routes.html)
// Соответствие индексов совпадает с прошивкой (см. netserver.cpp):
// источники: 0=RADIO, 1=SD, 2=BT(прием); потребители: 0=LOCAL, 1=BT_OUT

var routeState = { source: -1, sink: -1 };
var routeTimer = null;

var btFetched = false;

// алиса: BT-цель (этап 9, шаг 8) — запрашиваем один раз, когда ws открылся
function btMaybeFetch(){
  if(btFetched) return;
  if(typeof websocket !== 'undefined' && websocket && websocket.readyState === 1){
    websocket.send('getbt=1');
    btFetched = true;
  }
}

function routesInit(){
  if(routeTimer) clearInterval(routeTimer);
  document.querySelectorAll('#routetable td.rcell').forEach(function(cell){
    cell.addEventListener('click', routeCellClick);
  });

document.querySelector('[data-command="btsave"]').addEventListener('click', function(){
    websocket.send(`setbt=${getId("btname").value.replace(/\|/g," ")}|${getId("btlabel").value.replace(/\|/g," ")}`);
  });


  routeTimer = setInterval(routePoll, 2000);
  routePoll();

  btMaybeFetch();
}

function routePoll(){

    btMaybeFetch();

  if(typeof websocket !== 'undefined' && websocket && websocket.readyState === 1){
    websocket.send('getroute=1');
  }
}

// вызывается из script.js при получении {"route":{...}} (ответ на getroute
// или push от сервера при смене маршрута с пульта/энкодера)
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
  // порядок важен: сначала потребитель, потом источник.
  // Иначе переход (RADIO, BT_OUT) -> (BT, LOCAL) упрется в валидацию
  // на середине: BT + BT_OUT. Сначала sink, потом source — оба шага валидны.
  websocket.send('setsink='   + cell.dataset.sink);
  websocket.send('setsource=' + cell.dataset.src);
  // оптимистичный рендер; через ~1.2 с придет подтверждение или откат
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
