/* ============================================================
   Правки этапа 8 (BT-источник) в этом файле:
     - btPlaySample(): сэмпл стереопары в общий тракт
       (громкость/баланс/IIR/VU/мьют — как у радио и SD);
     - btSetStatus()/btSetSampleRate(): статус и частота потока
       для BT-источника;
     - m_f_extVU: «VU кормит внешний источник» — Audio::loop не
       трогает VU, пока идёт BT (флаг ставит btsource);
     - btsource::service() вызывается из loop(): авто-пауза/
       возобновление BT в безопасном контексте;
     - PR_STOP / PR_PLAY / PR_TOGGLE в BT-режиме: клик энкодера
       = пауза/продолжение BT (toggle()/requestResume());
       PR_PLAY по играющему BT = выход в радио.
   ============================================================ */

#include "options.h"
#include "player.h"
#include "config.h"
#include "telnet.h"
#include "display.h"
#include "sdmanager.h"

#include "audioroute.h"
#include "btsource.h"

#include "network.h"

#include "netserver.h"
#include "timekeeper.h"
#include "../displays/tools/l10n.h"
#include "../pluginsManager/pluginsManager.h"
#ifdef USE_NEXTION
#include "../displays/nextion.h"
#endif
Player player;
QueueHandle_t playerQueue;

// ===== Этап 3: RX-дебаг (полный дуплекс) =====
#ifdef I2S_RX_DEBUG
static TaskHandle_t rxDebugTask = nullptr;

static void rxDebugLoop(void* arg) {
  static uint8_t buf[1024];
  static uint32_t total = 0, nonzero = 0;
  size_t n;
  uint32_t last = millis();
  for (;;) {
    if (i2s_read(I2S_NUM_0, buf, sizeof(buf), &n, portMAX_DELAY) == ESP_OK && n > 0) {
      total += n;
      for (size_t i = 0; i < n; i++) if (buf[i]) nonzero++;
    }
    uint32_t now = millis();
    if (now - last > 5000) {
      last = now;
      Serial.printf("[RX] %u байт/5с, ненулевых: %u\n", (unsigned)total, (unsigned)nonzero);
      total = 0; nonzero = 0;
    }
  }
}
#endif
// ===== Этап 3: RX-дебаг (полный дуплекс) =====




#if VS1053_CS!=255 && !I2S_INTERNAL
  #if VS_HSPI
    Player::Player(): Audio(VS1053_CS, VS1053_DCS, VS1053_DREQ, &SPI2) {}
  #else
    Player::Player(): Audio(VS1053_CS, VS1053_DCS, VS1053_DREQ, &SPI) {}
  #endif
  void ResetChip(){
    pinMode(VS1053_RST, OUTPUT);
    digitalWrite(VS1053_RST, LOW);
    delay(30);
    digitalWrite(VS1053_RST, HIGH);
    delay(100);
  }
#else
  #if !I2S_INTERNAL
    Player::Player() {}
  #else
    Player::Player(): Audio(true, I2S_DAC_CHANNEL_BOTH_EN)  {}
  #endif
#endif


void Player::init() {
  Serial.print("##[BOOT]#\tplayer.init\t");
  playerQueue=NULL;
  _resumeFilePos = 0;
  _hasError=false;
  playerQueue = xQueueCreate( 5, sizeof( playerRequestParams_t ) );
  setOutputPins(false);
  delay(50);
#ifdef MQTT_ROOT_TOPIC
  memset(burl, 0, MQTT_BURL_SIZE);
#endif
  if(MUTE_PIN!=255) pinMode(MUTE_PIN, OUTPUT);
  #if I2S_DOUT!=255
    #if !I2S_INTERNAL
    // было:
    //  setPinout(I2S_BCLK, I2S_LRC, I2S_DOUT);
    //стало 
    setPinout(I2S_BCLK, I2S_LRC, I2S_DOUT, I2S_DIN);
    
    #endif
  #else
    SPI.begin();
    if(VS1053_RST>0) ResetChip();
    begin();
  #endif
  setBalance(config.store.balance);
  setTone(config.store.bass, config.store.middle, config.store.trebble);
  setVolume(0);
  _status = STOPPED;
  _volTimer=false;
  //randomSeed(analogRead(0));
  #if PLAYER_FORCE_MONO
    forceMono(true);
  #endif
  _loadVol(config.store.volume);
  setConnectionTimeout(CONNECTION_TIMEOUT, CONNECTION_TIMEOUT_SSL);
  Serial.println("done");

  // ===== Этап 3: RX-дебаг (полный дуплекс) =====
#ifdef I2S_RX_DEBUG
    xTaskCreatePinnedToCore(rxDebugLoop, "rx_dbg", 4096, NULL, 1, &rxDebugTask, 0);
  #endif
// ===== Этап 3: RX-дебаг (полный дуплекс) =====  

}

void Player::sendCommand(playerRequestParams_t request){
  if(playerQueue==NULL) return;
  xQueueSend(playerQueue, &request, PLQ_SEND_DELAY);
}

void Player::resetQueue(){
  if(playerQueue!=NULL) xQueueReset(playerQueue);
}

void Player::stopInfo() {
  config.setSmartStart(0);
  netserver.requestOnChange(MODE, 0);
}




void Player::setError(){
  _hasError=true;
  config.setTitle(config.tmpBuf);
  telnet.printf("##ERROR#:\t%s\n", config.tmpBuf);
}

void Player::setError(const char *e){
  strlcpy(config.tmpBuf, e, sizeof(config.tmpBuf));
  setError();
}

void Player::_stop(bool alreadyStopped){
  log_i("%s called", __func__);
  if(config.getMode()==PM_SDCARD && !alreadyStopped) config.sdResumePos = player.getFilePos();
  _status = STOPPED;
  setOutputPins(false);
  if(!_hasError) config.setTitle((display.mode()==LOST || display.mode()==UPDATING)?"":LANG::const_PlStopped);
  config.station.bitrate = 0;
  config.setBitrateFormat(BF_UNKNOWN);
  #ifdef USE_NEXTION
    nextion.bitrate(config.station.bitrate);
  #endif
  setDefaults();
  if(!alreadyStopped) stopSong();

//алиса: вычищаем DMA-буфер — хвост звука в I2S доигрывает после STOP,
  // обнуляем его, чтобы тишина наступала мгновенно. Только на локальном выходе:
  // при sink=BT_A2DP тракт уходит в Bluetooth, там DMA не при чём.
  if (audioroute::sink() == audioroute::AudioSink::LOCAL) i2s_zero_dma_buffer(I2S_NUM_0);



  netserver.requestOnChange(BITRATE, 0);
  display.putRequest(DBITRATE);
  display.putRequest(PSTOP);
  //setDefaults();
  //if(!alreadyStopped) stopSong();
  if(!lockOutput) stopInfo();
  if (player_on_stop_play) player_on_stop_play();
  pm.on_stop_play();
}

void Player::initHeaders(const char *file) {
  if(strlen(file)==0 || true) return; //TODO Read TAGs
  connecttoFS(sdman,file);
  eofHeader = false;
  while(!eofHeader) Audio::loop();
  //netserver.requestOnChange(SDPOS, 0);
  setDefaults();
}
void resetPlayer(){
  if(!config.store.watchdog) return;
  player.resetQueue();
  player.sendCommand({PR_STOP, 0});
  player.loop();
}

#ifndef PL_QUEUE_TICKS
  #define PL_QUEUE_TICKS 0
#endif
#ifndef PL_QUEUE_TICKS_ST
  #define PL_QUEUE_TICKS_ST 15
#endif
void Player::loop() {
  if(playerQueue==NULL) return;

  // этап 8, шаг 4: в BT-режиме главная задача обслуживает авто-паузу по тишине
  if (audioroute::source() == audioroute::AudioSource::BT) btsource::service();
   audioroute::service();
  playerRequestParams_t requestP;


  if(xQueueReceive(playerQueue, &requestP, isRunning()?PL_QUEUE_TICKS:PL_QUEUE_TICKS_ST)){
    switch (requestP.type){
      //case PR_STOP: _stop(); break;
/*
      case PR_STOP: {
      // Этап 8, шаг 2: в BT-режиме PR_STOP глушит BT-источник, а не плеер
      if (audioroute::source() == audioroute::AudioSource::BT) { btsource::stop(); break; }
      _stop(); break;
    }
*/
		case PR_STOP: {
      // Этап 8, шаг 5: в BT-режиме клик = пауза/продолжение (мягкая пауза,
      // заголовок «STOPPED», будим повторным кликом) — как PR_TOGGLE
      if (audioroute::source() == audioroute::AudioSource::BT) { btsource::toggle(); break; }
      _stop(); break;
    }



      case PR_PLAY: {
        if (requestP.payload>0) {
          config.setLastStation((uint16_t)requestP.payload);
        }

        /*
 			// Этап 8, шаг 2: выбор станции в BT-режиме = возврат к радио
        if (audioroute::source() == audioroute::AudioSource::BT) {
          audioroute::setSource(audioroute::AudioSource::RADIO);
          break;
        }
        */
        if (audioroute::source() == audioroute::AudioSource::BT) {
          // этап 8, шаг 4: клик при авто-паузе — будим BT, а не уходим в радио
          Serial.printf("[BTSRC] PR_PLAY: автопауза=%d\n", btsource::autoPaused());  // ← ДОБАВИТЬ (диагностика, потом уберём)

          if (btsource::autoPaused()) { btsource::requestResume(); break; }
          audioroute::setSource(audioroute::AudioSource::RADIO);
          break;
        }



        _play((uint16_t)abs(requestP.payload)); 
        if (player_on_station_change) player_on_station_change(); 
        pm.on_station_change();
        break;
      }
      /*
			case PR_TOGGLE: {
        toggle();
        break;
      }
			*/
			case PR_TOGGLE: {
        if (audioroute::source() == audioroute::AudioSource::BT) { btsource::toggle(); break; }
        toggle();
        break;
      }

      case PR_VOL: {
        config.setVolume(requestP.payload);
        Audio::setVolume(volToI2S(requestP.payload));
        break;
      }
      #ifdef USE_SD
      case PR_CHECKSD: {
// Карта исчезла на ходу: откатываем маршрут на RADIO.
        // Меняем режим только при поднятой сети — иначе changeMode(PM_WEB)
        // при SDREADY упрётся в ESP.restart() из config.cpp.
        if(config.getMode()==PM_SDCARD && network.status==CONNECTED){
          if(!sdman.cardPresent()){
            Serial.println("[SDM] card lost -> откат на RADIO");
            sdman.stop();
            audioroute::onSourceLost();
            config.changeMode(PM_WEB);
            config.initPlaylistMode();
            netserver.requestOnChange(MODE, 0);
          }
        }
        break;

        }
      #endif
      case PR_VUTONUS: {
        if(config.vuThreshold>10) config.vuThreshold -=10;
        break;
      }
      case PR_BURL: {
      #ifdef MQTT_ROOT_TOPIC
        if(strlen(burl)>0){
          browseUrl();
        }
      #endif
        break;
      }
          
      default: break;
    }
  }
  Audio::loop();

//алиса: кеш позиции файла для netserver — читаем в задаче аудио,
  // чтобы сетевая задача не трогала файл (антипаника BTOUT)
  if (m_f_running) {
    g_audioPos  = getFilePos();
    g_audioSize = getFileSize();
    g_audioTime = getAudioCurrentTime();
    g_audioDur  = getAudioFileDuration();
  }

  //if(!isRunning() && _status==PLAYING) _stop(true);
// этап 8, шаг 3: в BT-режиме плеер формально «играет», но поток идёт
  // мимо Audio — не даём _stop() перетирать статус/TITLE/VU,
  // выставленные btsource::start()
  if(audioroute::source() != audioroute::AudioSource::BT && !isRunning() && _status==PLAYING) _stop(true);


  if(_volTimer){
    if((millis()-_volTicks)>3000){
      config.saveVolume();
      _volTimer=false;
    }
  }
  /*
#ifdef MQTT_ROOT_TOPIC
  if(strlen(burl)>0){
    browseUrl();
  }
#endif*/
}

void Player::setOutputPins(bool isPlaying) {
  if(REAL_LEDBUILTIN!=255) digitalWrite(REAL_LEDBUILTIN, LED_INVERT?!isPlaying:isPlaying);
  bool _ml = MUTE_LOCK?!MUTE_VAL:(isPlaying?!MUTE_VAL:MUTE_VAL);
  if(MUTE_PIN!=255) digitalWrite(MUTE_PIN, _ml);
}

void Player::_play(uint16_t stationId) {
  log_i("%s called, stationId=%d", __func__, stationId);
  _hasError=false;
  setDefaults();
  _status = STOPPED;
  setOutputPins(false);
  remoteStationName = false;
  
  if(!config.prepareForPlaying(stationId)) return;
  _loadVol(config.store.volume);
  
  bool isConnected = false;
  if(config.getMode()==PM_SDCARD && SDC_CS!=255){
    isConnected=connecttoFS(sdman,config.station.url,config.sdResumePos==0?_resumeFilePos:config.sdResumePos-player.sd_min);
  }else {
    config.saveValue(&config.store.play_mode, static_cast<uint8_t>(PM_WEB));
  }
  connproc = false;
  if(config.getMode()==PM_WEB) isConnected=connecttohost(config.station.url);
  connproc = true;
  if(isConnected){
    _status = PLAYING;
    config.configPostPlaying(stationId);
    setOutputPins(true);
    if (player_on_start_play) player_on_start_play();
    pm.on_start_play();
  }else{
    telnet.printf("##ERROR#:\tError connecting to %.128s\n", config.station.url);
    snprintf(config.tmpBuf, sizeof(config.tmpBuf), "Error connecting to %.128s", config.station.url); setError();
    _stop(true);
  };
}

#ifdef MQTT_ROOT_TOPIC
void Player::browseUrl(){
  _hasError=false;
  remoteStationName = true;
  config.setDspOn(1);
  resumeAfterUrl = _status==PLAYING;
  display.putRequest(PSTOP);
  setOutputPins(false);
  config.setTitle(LANG::const_PlConnect);
  if (connecttohost(burl)){
    _status = PLAYING;
    config.setTitle("");
    netserver.requestOnChange(MODE, 0);
    setOutputPins(true);
    display.putRequest(PSTART);
    if (player_on_start_play) player_on_start_play();
    pm.on_start_play();
  }else{
    telnet.printf("##ERROR#:\tError connecting to %.128s\n", burl);
    snprintf(config.tmpBuf, sizeof(config.tmpBuf), "Error connecting to %.128s", burl); setError();
    _stop(true);
  }
  //memset(burl, 0, MQTT_BURL_SIZE);
}
#endif

void Player::prev() {
  uint16_t lastStation = config.lastStation();
  if(config.getMode()==PM_WEB || !config.store.sdsnuffle){
    if (lastStation == 1) config.lastStation(config.playlistLength()); else config.lastStation(lastStation-1);
  }
  sendCommand({PR_PLAY, config.lastStation()});
}

void Player::next() {
  uint16_t lastStation = config.lastStation();
  if(config.getMode()==PM_WEB || !config.store.sdsnuffle){
    if (lastStation == config.playlistLength()) config.lastStation(1); else config.lastStation(lastStation+1);
  }else{
    config.lastStation(random(1, config.playlistLength()));
  }
  sendCommand({PR_PLAY, config.lastStation()});
}

void Player::toggle() {
  if (_status == PLAYING) {
    sendCommand({PR_STOP, 0});
  } else {
    sendCommand({PR_PLAY, config.lastStation()});
  }
}

void Player::stepVol(bool up) {
  if (up) {
    if (config.store.volume <= 254 - config.store.volsteps) {
      setVol(config.store.volume + config.store.volsteps);
    }else{
      setVol(254);
    }
  } else {
    if (config.store.volume >= config.store.volsteps) {
      setVol(config.store.volume - config.store.volsteps);
    }else{
      setVol(0);
    }
  }
}

//алиса  
// Преобразование «сырой» ручки громкости (0..254, как хранится в config.store.volume)
// в фактическое значение для ЦАПа/VS1053.
// Учитываются два ограничения:
//   - config.station.ovol — per-station offset: верх шкалы сдвигается на 254 - ovol*3,
//     так станция с «громким» потоком не орёт на той же ручке;
//   - MAX_VOL (options.h) — общий программный предел усиления.
// Диапазон 0..MAX_VOL размазывается на весь ход ручки ВЫШЕ предела: значение на
// ЦАПе никогда не превысит MAX_VOL, но визуально ручка продолжает доходить до 254.
// (Альтернатива — жёсткое отсечение: map(..., 0, 254), тогда движение ручки выше
// MAX_VOL не меняет звук. Для смены варианта править аргумент функции map().)
uint8_t Player::volToI2S(uint8_t volume) {

  if (audioroute::muted()) return 0;   // алиса: мьют — кодек молчит, конфиг не трогается

  int vol = map(volume, 0, 254 - config.station.ovol * 3, 0, MAX_VOL);
  if (vol > MAX_VOL) vol = MAX_VOL;   // реальный потолок
  if (vol < 0) vol = 0;
  return vol;
}


void Player::_loadVol(uint8_t volume) {
  setVolume(volToI2S(volume));
}

void Player::setVol(uint8_t volume) {
  _volTicks = millis();
  _volTimer = true;
  player.sendCommand({PR_VOL, volume});
}
