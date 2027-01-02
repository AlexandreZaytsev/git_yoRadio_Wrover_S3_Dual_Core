#include "options.h"
#include "Arduino.h"
#include <SPIFFS.h>
#include <Update.h>
#include "config.h"
#include "netserver.h"
#include "player.h"
#include "telnet.h"
#include "display.h"
#include "network.h"
#include "mqtt.h"
#include "controls.h"
#include "commandhandler.h"
#include "timekeeper.h"
#include "../displays/dspcore.h"
#include "../displays/widgets/widgetsconfig.h" //BitrateFormat
#include "audioroute.h"
#include "wrlink.h"

#if DSP_MODEL==DSP_DUMMY
#define DUMMYDISPLAY
#endif

#ifdef USE_SD
#include "sdmanager.h"
#endif
#ifndef MIN_MALLOC
#define MIN_MALLOC 24112
#endif
#ifndef NSQ_SEND_DELAY
  //#define NSQ_SEND_DELAY       portMAX_DELAY
  #define NSQ_SEND_DELAY       pdMS_TO_TICKS(300)
#endif
#ifndef NS_QUEUE_TICKS
  //#define NS_QUEUE_TICKS pdMS_TO_TICKS(2)
  #define NS_QUEUE_TICKS 0
#endif

#ifdef DEBUG_V
#define DBGVB( ... ) { char buf[200]; sprintf( buf, __VA_ARGS__ ) ; Serial.print("[DEBUG]\t"); Serial.println(buf); }
#else
#define DBGVB( ... )
#endif

//#define CORS_DEBUG //Enable CORS policy: 'Access-Control-Allow-Origin' (for testing)

NetServer netserver;

AsyncWebServer webserver(80);
AsyncWebSocket websocket("/ws");

void handleUpload(AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final);
void handleIndex(AsyncWebServerRequest * request);
void handleNotFound(AsyncWebServerRequest * request);
void onWsEvent(AsyncWebSocket *server, AsyncWebSocketClient *client, AwsEventType type, void *arg, uint8_t *data, size_t len);


//алиса: отложенные команды — применяются ТОЛЬКО в главной задаче (main.cpp loop)
static volatile int s_changeModePending = -1;

//алиса: wifi scan/save (шаг Б2) — состояние скана эфира и флаг «сохранить с ребутом»
static volatile bool s_wifiScanActive  = false;  // скан запущен, ждём завершения
static volatile bool s_wifiSaveReboot  = false;  // после сохранения wifi.csv нужен ребут

//алиса: пауза воспроизведения на время страницы настроек
static volatile bool  s_settingsOpen = false;  // страница настроек открыта
static volatile int8_t s_settingsReq = -1;     // -1 = нет запроса, 0 = пауза, 1 = продолжить
static volatile uint8_t s_settingsClient = 0;  // кто открыл настройки (id ws-клиента)
static volatile uint32_t s_settingsResumeAt = 0;  // отложенный возврат звука (страховка)
//алиса: BT-скан (этап 9, шаг 2) — флаг «список уже разослан ws-клиентам»
static volatile bool s_btListSent = false;
//алиса (Б1): кеш последнего JSON скана — опоздавшие клиенты могут запросить его сами
static char s_btScanJson[1100] = "";


//алиса (скан в Settings): скан работает только в SOURCE. Мастер сам
//переключает роль Wrover на время скана и возвращает её после DONE/таймаута.
static volatile bool s_btScanPending  = false;  // ждём подтверждения SOURCE, чтобы послать BTSCAN
static bool s_btScanSwitched = false;           // роль включили сами — обязаны вернуть
static uint32_t s_btScanSwitchMs = 0;

static int8_t s_btScanPrevSink = -1;   // прежний потребитель: 0 = LOCAL, 1 = BT_A2DP

bool  shouldReboot  = false;
#ifdef MQTT_ROOT_TOPIC
//Ticker mqttplaylistticker;
bool  mqttplaylistblock = false;
void mqttplaylistSend() {
  mqttplaylistblock = true;
//  mqttplaylistticker.detach();
  mqttPublishPlaylist();
  mqttplaylistblock = false;
}
#endif

char* updateError() {
  sprintf(netserver.nsBuf, "Update failed with error (%d)<br /> %s", (int)Update.getError(), Update.errorString());
  return netserver.nsBuf;
}

bool NetServer::begin(bool quiet) {
  if(network.status==SDREADY) return true;
  if(!quiet) Serial.print("##[BOOT]#\tnetserver.begin\t");
  importRequest = IMDONE;
  irRecordEnable = false;
  playerBufMax = psramInit()?300000:1600 * config.store.abuff;
  nsQueue = xQueueCreate( 20, sizeof( nsRequestParams_t ) );
  while(nsQueue==NULL){;}

  webserver.on("/", HTTP_ANY, handleIndex);
  webserver.onNotFound(handleNotFound);
  webserver.onFileUpload(handleUpload);

webserver.on("/style.css", HTTP_GET, [](AsyncWebServerRequest *request){
    if (SPIFFS.exists("/www/style.css")) {
      AsyncWebServerResponse *response = request->beginResponse(SPIFFS, "/www/style.css", "text/css");
      response->addHeader("Cache-Control", "no-cache");
      request->send(response);
    } else {
      request->send(404, "text/plain", "style.css missing");
    }
  });

// алиса: /routes.html — страница Tune. Оболочку отдаём здесь, ДО serveStatic:
// иначе статический раздачик отдаст фрагмент routes.html голым (без стилей и JS).
webserver.on("/routes.html", HTTP_GET, [](AsyncWebServerRequest *request){
    if (SPIFFS.exists("/www/index.html")) {
      AsyncWebServerResponse *response = request->beginResponse(SPIFFS, "/www/index.html", "text/html");
      response->addHeader("Cache-Control", "no-cache");
      request->send(response);
    } else {
      AsyncWebServerResponse *response = request->beginResponse_P(200, "text/html", index_html);
      response->addHeader("Cache-Control", "no-cache");
      request->send(response);
    }
});



  webserver.serveStatic("/", SPIFFS, "/www/").setCacheControl("max-age=31536000");

  #ifdef CORS_DEBUG
  DefaultHeaders::Instance().addHeader(F("Access-Control-Allow-Origin"), F("*"));
  DefaultHeaders::Instance().addHeader(F("Access-Control-Allow-Headers"), F("content-type"));
#endif
  webserver.begin();
  //if(strlen(config.store.mdnsname)>0)
  //  MDNS.begin(config.store.mdnsname);
  websocket.onEvent(onWsEvent);
  webserver.addHandler(&websocket);
  if(!quiet) Serial.println("done");
  return true;
}

size_t NetServer::chunkedHtmlPageCallback(uint8_t* buffer, size_t maxLen, size_t index){
  File requiredfile;
  bool sdpl = strcmp(netserver.chunkedPathBuffer, PLAYLIST_SD_PATH) == 0;
  if(sdpl){
    requiredfile = config.SDPLFS()->open(netserver.chunkedPathBuffer, "r");
  }else{
    requiredfile = SPIFFS.open(netserver.chunkedPathBuffer, "r");
  }
  if (!requiredfile) return 0;
  size_t filesize = requiredfile.size();
  size_t needread = filesize - index;
  if (!needread) {
    requiredfile.close();
    display.unlock();
    return 0;
  }
  #ifdef MAX_PL_READ_BYTES
    if(maxLen>MAX_PL_READ_BYTES) maxLen=MAX_PL_READ_BYTES;
  #endif
  size_t canread = (needread > maxLen) ? maxLen : needread;
  DBGVB("[%s] seek to %d in %s and read %d bytes with maxLen=%d", __func__, index, netserver.chunkedPathBuffer, canread, maxLen);
  //netserver.loop();
  requiredfile.seek(index, SeekSet);
  requiredfile.read(buffer, canread);
  index += canread;
  if (requiredfile) requiredfile.close();
  return canread;
}

void NetServer::chunkedHtmlPage(const String& contentType, AsyncWebServerRequest *request, const char * path) {
  memset(chunkedPathBuffer, 0, sizeof(chunkedPathBuffer));
  strlcpy(chunkedPathBuffer, path, sizeof(chunkedPathBuffer)-1);
  AsyncWebServerResponse *response;
  #ifndef NETSERVER_LOOP1
  display.lock();
  #endif
  response = request->beginChunkedResponse(contentType, chunkedHtmlPageCallback);
  
  //алиса
  //  response->addHeader("Cache-Control","max-age=31536000");
  // списки, которые правят из веб-морды, — без кеша; остальное можно в длинный
//    bool nocache = (strcmp(path, SSIDS_PATH) == 0 || strcmp(path, TMP_PATH) == 0 || strcmp(path, PLAYLIST_PATH) == 0);
    bool nocache = (strcmp(path, SSIDS_PATH) == 0 || strcmp(path, TMP_PATH) == 0 || strcmp(path, PLAYLIST_PATH) == 0 || strcmp(path, BTLIST_PATH) == 0);


    response->addHeader("Cache-Control", nocache ? "no-cache" : "max-age=31536000");

  request->send(response);
}

#ifndef DSP_NOT_FLIPPED
  #define DSP_CAN_FLIPPED true
#else
  #define DSP_CAN_FLIPPED false
#endif
#if !defined(HIDE_WEATHER) && (!defined(DUMMYDISPLAY) && !defined(USE_NEXTION))
  #define SHOW_WEATHER  true
#else
  #define SHOW_WEATHER  false
#endif

const char *getFormat(BitrateFormat _format) {
  switch (_format) {
    case BF_MP3:  return "MP3";
    case BF_AAC:  return "AAC";
    case BF_FLAC: return "FLC";
    case BF_OGG:  return "OGG";
    case BF_WAV:  return "WAV";
    default:      return "bitrate";
  }
}

void NetServer::processQueue(){
  if(nsQueue==NULL) return;
  nsRequestParams_t request;
  if(xQueueReceive(nsQueue, &request, NS_QUEUE_TICKS)){
    uint8_t clientId = request.clientId;
    wsBuf[0]='\0';
    switch (request.type) {
      case PLAYLIST:        getPlaylist(clientId); break;
      case PLAYLISTSAVED:   {
        #ifdef USE_SD
        if(config.getMode()==PM_SDCARD) {
        //  config.indexSDPlaylist();
          config.initSDPlaylist();
        }
        #endif
        if(config.getMode()==PM_WEB){
          config.indexPlaylist(); 
          config.initPlaylist(); 
        }
        getPlaylist(clientId); break;
      }
      case GETACTIVE: {
          bool dbgact = false, nxtn=false;
          //String act = F("\"group_wifi\",");
/*
          nsBuf[0]='\0';
          APPEND_GROUP("group_wifi");
          if (network.status == CONNECTED) {
*/

          nsBuf[0]='\0';
          APPEND_GROUP("group_wifi");
          APPEND_GROUP("group_bt");   // алиса (И13): BT всегда доступен, и в AP-режиме
          if (network.status == CONNECTED) {

            //act += F("\"group_system\",");
            APPEND_GROUP("group_system");
            if (BRIGHTNESS_PIN != 255 || DSP_CAN_FLIPPED || DSP_MODEL == DSP_NOKIA5110 || dbgact)    APPEND_GROUP("group_display");
          #ifdef USE_NEXTION
                                                                APPEND_GROUP("group_nextion");
            if (!SHOW_WEATHER || dbgact)                        APPEND_GROUP("group_weather");
            nxtn=true;
          #endif
                                                              #if defined(LCD_I2C) || defined(DSP_OLED)
                                                                APPEND_GROUP("group_oled");
                                                              #endif
                                                              #if !defined(HIDE_VU) && !defined(DUMMYDISPLAY)
                                                                APPEND_GROUP("group_vu");
                                                              #endif
            if (BRIGHTNESS_PIN != 255 || nxtn || dbgact)        APPEND_GROUP("group_brightness");
            if (DSP_CAN_FLIPPED || dbgact)                      APPEND_GROUP("group_tft");
            if (TS_MODEL != TS_MODEL_UNDEFINED || dbgact)       APPEND_GROUP("group_touch");
            if (DSP_MODEL == DSP_NOKIA5110)                     {APPEND_GROUP("group_nokia");}
                                                                APPEND_GROUP("group_timezone");
            if (SHOW_WEATHER || dbgact)                         {APPEND_GROUP("group_weather");}
                                                                APPEND_GROUP("group_controls");
            if (ENC_BTNL != 255 || ENC2_BTNL != 255 || dbgact)  APPEND_GROUP("group_encoder");
            if (IR_PIN != 255 || dbgact)                        APPEND_GROUP("group_ir");
            if (!psramInit())                                   APPEND_GROUP("group_buffer");
                                                              #if RTCSUPPORTED
                                                                APPEND_GROUP("group_rtc");
                                                              #else
                                                                APPEND_GROUP("group_wortc");
                                                              #endif
          }
          size_t len = strlen(nsBuf);
          if (len > 0 && nsBuf[len - 1] == ',') nsBuf[len - 1] = '\0';
          
          snprintf(wsBuf, sizeof(wsBuf), "{\"act\":[%s]}", nsBuf);
          break;
        }
      case GETINDEX:      {
          requestOnChange(STATION, clientId); 
          requestOnChange(TITLE, clientId); 
          requestOnChange(VOLUME, clientId); 
          requestOnChange(EQUALIZER, clientId); 
          requestOnChange(BALANCE, clientId); 
          requestOnChange(BITRATE, clientId); 
          requestOnChange(MODE, clientId); 
          requestOnChange(ROUTE, clientId);
          requestOnChange(SDINIT, clientId);
          requestOnChange(GETPLAYERMODE, clientId); 
          requestOnChange(MUTE, clientId);    // алиса: состояние мьюта сразу после загрузки страницы
          if (config.getMode()==PM_SDCARD) { requestOnChange(SDPOS, clientId); requestOnChange(SDLEN, clientId); requestOnChange(SDSNUFFLE, clientId); } 
          return; 
          break;
        }
      case GETSYSTEM:     sprintf (wsBuf, "{\"sst\":%d,\"aif\":%d,\"vu\":%d,\"softr\":%d,\"vut\":%d,\"mdns\":\"%s\",\"ipaddr\":\"%s\", \"abuff\": %d, \"telnet\": %d, \"watchdog\": %d }", 
                                  config.store.smartstart != 2, 
                                  config.store.audioinfo, 
                                  config.store.vumeter, 
                                  config.store.softapdelay,
                                  config.vuThreshold,
                                  config.store.mdnsname,
                                  config.ipToStr(WiFi.localIP()),
                                  config.store.abuff,
                                  config.store.telnet,
                                  config.store.watchdog); 
                                  break;
      case GETSCREEN:     sprintf (wsBuf, "{\"flip\":%d,\"inv\":%d,\"nump\":%d,\"tsf\":%d,\"tsd\":%d,\"dspon\":%d,\"br\":%d,\"con\":%d,\"scre\":%d,\"scrt\":%d,\"scrb\":%d,\"scrpe\":%d,\"scrpt\":%d,\"scrpb\":%d}", 
                                  config.store.flipscreen, 
                                  config.store.invertdisplay, 
                                  config.store.numplaylist, 
                                  config.store.fliptouch, 
                                  config.store.dbgtouch, 
                                  config.store.dspon, 
                                  config.store.brightness, 
                                  config.store.contrast,
                                  config.store.screensaverEnabled,
                                  config.store.screensaverTimeout,
                                  config.store.screensaverBlank,
                                  config.store.screensaverPlayingEnabled,
                                  config.store.screensaverPlayingTimeout,
                                  config.store.screensaverPlayingBlank);
                                  break;
      case GETTIMEZONE:   sprintf (wsBuf, "{\"tzh\":%d,\"tzm\":%d,\"sntp1\":\"%s\",\"sntp2\":\"%s\", \"timeint\":%d,\"timeintrtc\":%d}", 
                                  config.store.tzHour, 
                                  config.store.tzMin, 
                                  config.store.sntp1, 
                                  config.store.sntp2,
                                  config.store.timeSyncInterval,
                                  config.store.timeSyncIntervalRTC); 
                                  break;
      case GETWEATHER:    sprintf (wsBuf, "{\"wen\":%d,\"wlat\":\"%s\",\"wlon\":\"%s\",\"wkey\":\"%s\",\"wint\":%d}", 
                                  config.store.showweather, 
                                  config.store.weatherlat, 
                                  config.store.weatherlon, 
                                  config.store.weatherkey,
                                  config.store.weatherSyncInterval); 
                                  break;
      case GETCONTROLS:   sprintf (wsBuf, "{\"vols\":%d,\"enca\":%d,\"irtl\":%d,\"skipup\":%d}", 
                                  config.store.volsteps, 
                                  config.store.encacc, 
                                  config.store.irtlp,
                                  config.store.skipPlaylistUpDown); 
                                  break;
      case DSPON:         sprintf (wsBuf, "{\"dspontrue\":%d}", 1); break;
      case STATION:       requestOnChange(STATIONNAME, clientId); requestOnChange(ITEM, clientId); break;
      case STATIONNAME:   sprintf (wsBuf, "{\"payload\":[{\"id\":\"nameset\", \"value\": \"%s\"}]}", config.station.name); break;
      case ITEM:          sprintf (wsBuf, "{\"current\": %d}", config.lastStation()); break;
      case TITLE:         sprintf (wsBuf, "{\"payload\":[{\"id\":\"meta\", \"value\": \"%s\"}]}", config.station.title); telnet.printf("##CLI.META#: %s\n> ", config.station.title); break;
      case VOLUME:        sprintf (wsBuf, "{\"payload\":[{\"id\":\"volume\", \"value\": %d}]}", config.store.volume); telnet.printf("##CLI.VOL#: %d\n", config.store.volume); break;
      case NRSSI:         sprintf (wsBuf, "{\"payload\":[{\"id\":\"rssi\", \"value\": %d}, {\"id\":\"heap\", \"value\": %d}]}", rssi, (player.isRunning() && config.store.audioinfo)?(int)(100*player.inBufferFilled()/playerBufMax):0); /*rssi = 255;*/ break;
/*
      case SDPOS:         sprintf (wsBuf, "{\"sdpos\": %lu,\"sdend\": %lu,\"sdtpos\": %lu,\"sdtend\": %lu}", 
                                  player.getFilePos(), 
                                  player.getFileSize(), 
                                  player.getAudioCurrentTime(), 
                                  player.getAudioFileDuration()); 
                                  break;

 */
case SDPOS:         if (player.isRunning()) {
                            sprintf (wsBuf, "{\"sdpos\": %lu,\"sdend\": %lu,\"sdtpos\": %lu,\"sdtend\": %lu}",
                                      (unsigned long)g_audioPos,
                                      (unsigned long)g_audioSize,
                                      (unsigned long)g_audioTime,
                                      (unsigned long)g_audioDur);
                          } else {
                            sprintf (wsBuf, "{\"sdpos\": 0,\"sdend\": 0,\"sdtpos\": 0,\"sdtend\": 0}");
                          }
                          break;

     case SDLEN:         sprintf (wsBuf, "{\"sdmin\": %lu,\"sdmax\": %lu}", player.sd_min, player.sd_max); break;
      case SDSNUFFLE:     sprintf (wsBuf, "{\"snuffle\": %d}", config.store.sdsnuffle); break;
      case BITRATE:       sprintf (wsBuf, "{\"payload\":[{\"id\":\"bitrate\", \"value\": %d}, {\"id\":\"fmt\", \"value\": \"%s\"}]}", config.station.bitrate, getFormat(config.configFmt)); break;
      case MODE:          sprintf (wsBuf, "{\"payload\":[{\"id\":\"playerwrap\", \"value\": \"%s\"}]}", player.status() == PLAYING ? "playing" : "stopped"); telnet.info(); break;
      case ROUTE:         sprintf (wsBuf, "{\"route\":{\"source\":%d,\"sink\":%d}}", (int)audioroute::source(), (int)audioroute::sink()); break;
      case MUTE:          sprintf (wsBuf, "{\"mute\": %d}", audioroute::muted() ? 1 : 0); break;
      
      case EQUALIZER:     sprintf (wsBuf, "{\"payload\":[{\"id\":\"bass\", \"value\": %d}, {\"id\": \"middle\", \"value\": %d}, {\"id\": \"trebble\", \"value\": %d}]}", config.store.bass, config.store.middle, config.store.trebble); break;
      case BALANCE:       sprintf (wsBuf, "{\"payload\":[{\"id\": \"balance\", \"value\": %d}]}", config.store.balance); break;
      case SDINIT:        sprintf (wsBuf, "{\"sdinit\": %d}", SDC_CS!=255); break;
      case GETPLAYERMODE: sprintf (wsBuf, "{\"playermode\": \"%s\"}", config.getMode()==PM_SDCARD?"modesd":"modeweb"); break;
      #ifdef USE_SD
       // case CHANGEMODE:    config.changeMode(config.newConfigMode); return; break;
          case CHANGEMODE: s_changeModePending = config.newConfigMode; break;
       #endif
      default:          break;
    }
    if (strlen(wsBuf) > 0) {
      if (clientId == 0) { websocket.textAll(wsBuf); }else{ websocket.text(clientId, wsBuf); }
  #ifdef MQTT_ROOT_TOPIC
      if (clientId == 0 && (request.type == STATION || request.type == ITEM || request.type == TITLE || request.type == MODE)) mqttPublishStatus();
      if (clientId == 0 && request.type == VOLUME) mqttPublishVolume();
  #endif
    }
  }
}

//алиса: маршруты — отложенное применение (этап 9, шаг 3)
static volatile int s_routeSrcPending  = -1;  // -1 = нет, иначе индекс источника 0/1/2
static volatile int s_routeSinkPending = -1;  // -1 = нет, иначе индекс потребителя 0/1
volatile uint32_t g_audioPos  = 0;
volatile uint32_t g_audioSize = 0;
volatile uint32_t g_audioTime = 0;
volatile uint32_t g_audioDur  = 0;



void NetServer::applyPending() {
  if (s_routeSinkPending >= 0 || s_routeSrcPending >= 0) {
    int sinkPending = s_routeSinkPending;  s_routeSinkPending = -1;
    int srcPending  = s_routeSrcPending;   s_routeSrcPending  = -1;
    if (sinkPending >= 0) {   // порядок: сначала потребитель, потом источник
      audioroute::setSink(sinkPending ? audioroute::AudioSink::BT_A2DP
                                      : audioroute::AudioSink::LOCAL);
    }
    if (srcPending >= 0) {
      audioroute::setSource((audioroute::AudioSource)srcPending);
    }
    netserver.requestOnChange(ROUTE, 0);
  }
  if (s_changeModePending >= 0) {
    int m = s_changeModePending;  s_changeModePending = -1;
    config.changeMode(m);
  }

//алиса: отложенный возврат — страница настроек не переподключилась за 3 с
  if (s_settingsResumeAt != 0 && (int32_t)(millis() - s_settingsResumeAt) >= 0) {
    s_settingsResumeAt = 0;
    s_settingsOpen = false;
    s_settingsReq = 1;
  }

  //алиса: пауза/продолжение со страницы настроек
  if (s_settingsReq >= 0) {
    int req = s_settingsReq;  s_settingsReq = -1;
    if (req == 0) {
      netserver.resumePlay = player.isRunning();   // запомнили, играл ли до входа
      if (netserver.resumePlay) player.sendCommand({PR_STOP, 0});
    } else {
      if (netserver.resumePlay) player.sendCommand({PR_PLAY, -config.lastStation()});
      netserver.resumePlay = false;
    }
  }



}


void NetServer::loop() {
  if(network.status==SDREADY) return;
/*
//алиса: применение команд маршрутов из главного лупа
  if (s_routeSinkPending >= 0 || s_routeSrcPending >= 0) {
    if (s_routeSinkPending >= 0) {   // порядок: сначала потребитель, потом источник
      audioroute::setSink(s_routeSinkPending ? audioroute::AudioSink::BT_A2DP
                                             : audioroute::AudioSink::LOCAL);
      s_routeSinkPending = -1;
    }
    if (s_routeSrcPending >= 0) {
      audioroute::setSource((audioroute::AudioSource)s_routeSrcPending);
      s_routeSrcPending = -1;
    }
    netserver.requestOnChange(ROUTE, 0);
  }
*/
/*
//алиса: применение команд маршрутов из главного лупа
  if (s_routeSinkPending >= 0 || s_routeSrcPending >= 0) {
    int sinkPending = s_routeSinkPending;  s_routeSinkPending = -1;
    int srcPending  = s_routeSrcPending;   s_routeSrcPending  = -1;
    if (sinkPending >= 0) {   // порядок: сначала потребитель, потом источник
      audioroute::setSink(sinkPending ? audioroute::AudioSink::BT_A2DP
                                      : audioroute::AudioSink::LOCAL);
    }
    if (srcPending >= 0) {
      audioroute::setSource((audioroute::AudioSource)s_routeSrcPending);
    }
    netserver.requestOnChange(ROUTE, 0);
  }  
*/


  if (shouldReboot) {
    Serial.println("Rebooting...");
    delay(100);
    ESP.restart();
  }
  processQueue();
  websocket.cleanupClients();

  //алиса: wifi scan (шаг Б2) — проверяем, не завершился ли асинхронный скан
  if (s_wifiScanActive) {
    int n = WiFi.scanComplete();
    if (n >= 0 || n == WIFI_SCAN_FAILED) {
      s_wifiScanActive = false;
      sendScanList(n > 0 ? n : 0);   // 0 и FAILED шлём пустой список — селект честно скроется
      WiFi.scanDelete();
    }
  }

/*
  //алиса: роль SOURCE подтверждена (EVT MODE=SRC или STAT) — шлём BTSCAN
  if (s_btScanPending && wrlink::btoutOn()) {          // <-- СВЕРИТЬ имя флага
    s_btScanPending = false;
    wrlink::sendBtscan();
  }
*/

//алиса: BTSCAN шлём с задержкой — Wrover рестартует в SOURCE ~2 с,
  //запас двойной; btoutOn() не используем, это флаг S3, а не подтверждение роли
  if (s_btScanPending && millis() - s_btScanSwitchMs > 4000) {
    s_btScanPending = false;
    wrlink::sendBtscan();
  }



  //алиса: страховка — DONE не пришёл за 30 с (ERR/потеря), роль возвращаем
/*
  if (s_btScanSwitched && millis() - s_btScanSwitchMs > 30000) {
    s_btScanSwitched = false;
    s_btScanPending = false;
    wrlink::sendBtout(false);                          // <-- СВЕРИТЬ имя функции
    Serial.println("[WRLINK] scan timeout -> BTOUT restored");
  }
*/
 if (s_btScanSwitched && millis() - s_btScanSwitchMs > 30000) {
    s_btScanSwitched = false;
    s_btScanPending = false;
    s_routeSinkPending = (s_btScanPrevSink == 1) ? 1 : 0;
    wrlink::sendBtout(false);
    Serial.println("[WRLINK] scan timeout -> BTOUT restored");
  }



//алиса: BT-скан (этап 9, шаг 2) — готовый список рассылаем один раз
  if (wrlink::scanReady() && !s_btListSent) {
    s_btListSent = true;
    char bl[1100];

//    size_t off = (size_t)snprintf(bl, sizeof(bl), "{\"btlist\":[");
    size_t off = (size_t)snprintf(bl, sizeof(bl), "{\"btscanlist\":[");



    for (int i = 0; i < wrlink::scanCount(); i++) {
      String safe = wrlink::scanName(i);
      safe.replace("\"", "'");
      const char* comma = i ? "," : "";
      int need = snprintf(NULL, 0, "%s{\"mac\":\"%s\",\"name\":\"%s\"}",
                          comma, wrlink::scanMac(i), safe.c_str());
      if (need < 0 || off + (size_t)need + 3 > sizeof(bl)) break;
      off += (size_t)snprintf(bl + off, sizeof(bl) - off,
               "%s{\"mac\":\"%s\",\"name\":\"%s\"}",
               comma, wrlink::scanMac(i), safe.c_str());
    }
    snprintf(bl + off, sizeof(bl) - off, "]}");
    strlcpy(s_btScanJson, bl, sizeof(s_btScanJson));   // алиса (Б1): кеш для опоздавших
    Serial.printf("[BTSCAN] list sent: %d devices\n", wrlink::scanCount());
    websocket.textAll(bl);

   // if (s_btScanSwitched) { s_btScanSwitched = false; wrlink::sendBtout(false); }  // <-- СВЕРИТЬ имя функции
    if (s_btScanSwitched) {
      s_btScanSwitched = false;
      s_btScanPending = false;
      s_routeSinkPending = (s_btScanPrevSink == 1) ? 1 : 0;  // прежний потребитель
      wrlink::sendBtout(false);
    }

  }

//алиса (Б2): CONN=1/0 от Wrover -> всем клиентам морды
  {
    int8_t cs;
    if (wrlink::connPending(cs)) {
      char cbuf[16];
      snprintf(cbuf, sizeof(cbuf), "{\"conn\":%d}", (int)cs);
      websocket.textAll(cbuf);
    }
  }

  switch (importRequest) {
    case IMPL:    importPlaylist();  importRequest = IMDONE; break;
//    case IMWIFI:  config.saveWifi(); importRequest = IMDONE; break;
    case IMWIFI:
      //алиса: wifi (шаг Б2) — сохранение без ребута: TMP→SSIDS и перечитывание в ssids[],
      // текущее подключение не трогаем; ребут только по явному флагу от Save & Reboot
      config.saveWifiLive();
      importRequest = IMDONE;
      //алиса: фикс W-01 — перерисовка на морде только по факту завершённой записи
      websocket.textAll("{\"wifisaved\":1}");

      if (s_wifiSaveReboot) { s_wifiSaveReboot = false; shouldReboot = true; }
      break;

      case IMBT:
      //алиса (Б1): импорт bt.csv — TMP→BTLIST_PATH, список перечитывается в RAM.
      //Без ребута: цели — данные, не настройки подключения.
      if (SPIFFS.exists(TMP_PATH)) {
        if (SPIFFS.exists(BTLIST_PATH)) SPIFFS.remove(BTLIST_PATH);
        SPIFFS.rename(TMP_PATH, BTLIST_PATH);
        config.initBtList();
        websocket.textAll("{\"btsaved\":1}");
        Serial.printf("[BT] bt.csv imported, targets: %u\n", config.btCount);
      }
      importRequest = IMDONE;
      break;



    default:      break;
  }
  //processQueue();
}

#if IR_PIN!=255
void NetServer::irToWs(const char* protocol, uint64_t irvalue) {
  wsBuf[0]='\0';
  sprintf (wsBuf, "{\"ircode\": %llu, \"protocol\": \"%s\"}", irvalue, protocol);
  websocket.textAll(wsBuf);
}
void NetServer::irValsToWs() {
  if (!irRecordEnable) return;
  wsBuf[0]='\0';
  sprintf (wsBuf, "{\"irvals\": [%llu, %llu, %llu]}", config.ircodes.irVals[config.irindex][0], config.ircodes.irVals[config.irindex][1], config.ircodes.irVals[config.irindex][2]);
  websocket.textAll(wsBuf);
}

#endif

//алиса: wifi scan (шаг Б2) — сборка JSON списка сетей и рассылка всем клиентам
// печать с бегущим смещением: если сеть не влезает в wsBuf — список просто короче
void NetServer::sendScanList(int count) {
  size_t off = (size_t)snprintf(wsBuf, sizeof(wsBuf), "{\"scanlist\":[");
  int sent = 0;
  for (int i = 0; i < count && sent < 15; i++) {
    String safe = WiFi.SSID(i);
    if (safe.length() == 0) continue;                    // скрытые сети не показываем
    safe.replace("\"", "'");                             // кавычки ломают JSON
    const char* comma = sent ? "," : "";
    int need = snprintf(NULL, 0, "%s{\"ssid\":\"%s\",\"rssi\":%d,\"lock\":%d}",
                        comma, safe.c_str(), (int)WiFi.RSSI(i),
                        WiFi.encryptionType(i) != WIFI_AUTH_OPEN ? 1 : 0);
    if (need < 0 || off + (size_t)need + 3 > sizeof(wsBuf)) break;
    off += (size_t)snprintf(wsBuf + off, sizeof(wsBuf) - off,
             "%s{\"ssid\":\"%s\",\"rssi\":%d,\"lock\":%d}",
             comma, safe.c_str(), (int)WiFi.RSSI(i),
             WiFi.encryptionType(i) != WIFI_AUTH_OPEN ? 1 : 0);
    sent++;
  }
  snprintf(wsBuf + off, sizeof(wsBuf) - off, "]}");
  Serial.printf("[WIFI] scan done: %d of %d networks sent\n", sent, count);
  websocket.textAll(wsBuf);
}

void NetServer::onWsMessage(void *arg, uint8_t *data, size_t len, uint8_t clientId) {
  AwsFrameInfo *info = (AwsFrameInfo*)arg;
  if (info->final && info->index == 0 && info->len == len && info->opcode == WS_TEXT) {
    data[len] = 0;
    if (config.parseWsCommand((const char*)data, _wscmd, _wsval, 65)) {
      if (strcmp(_wscmd, "ping") == 0) {
        websocket.text(clientId, "{\"pong\": 1}");
        return;
      }
      if (strcmp(_wscmd, "trebble") == 0) {
        int8_t valb = atoi(_wsval);
        config.setTone(config.store.bass, config.store.middle, valb);
        return;
      }
      if (strcmp(_wscmd, "middle") == 0) {
        int8_t valb = atoi(_wsval);
        config.setTone(config.store.bass, valb, config.store.trebble);
        return;
      }
      if (strcmp(_wscmd, "bass") == 0) {
        int8_t valb = atoi(_wsval);
        config.setTone(valb, config.store.middle, config.store.trebble);
        return;
      }
      if (strcmp(_wscmd, "submitplaylistdone") == 0) {
#ifdef MQTT_ROOT_TOPIC
        //mqttplaylistticker.attach(5, mqttplaylistSend);
        timekeeper.waitAndDo(5, mqttplaylistSend);
#endif
        if (player.isRunning()) player.sendCommand({PR_PLAY, -config.lastStation()});
        return;
      }
      
      //алиса: маршруты аудио (этап 9, шаг 3)
      if (strcmp(_wscmd, "getroute") == 0) {
        char rbuf[96]; // локальный буфер: wsBuf занят очередью в другой задаче
        sprintf(rbuf, "{\"route\":{\"source\":%d,\"sink\":%d}}", (int)audioroute::source(), (int)audioroute::sink());
        websocket.text(clientId, rbuf);
        return;
      }

/*      
      //алиса: BT-цель для BT_OUT (этап 9, шаг 4) — отдаём морде текущие значения
      if (strcmp(_wscmd, "getbt") == 0) {
        char bbuf[96]; // локальный буфер: wsBuf занят очередью в другой задаче
        snprintf(bbuf, sizeof(bbuf), "{\"btname\":\"%s\",\"btlabel\":\"%s\"}",
                 config.store.btname, config.store.btlabel);
        websocket.text(clientId, bbuf);
        return;
      }
      //алиса: сохранение из морды. _wsval: "имя|лейбл" — '|' разделитель,
      // пробелы в имени колонки разрешены, parseWsCommand отрезает только первый пробел
      if (strcmp(_wscmd, "setbt") == 0) {
        char nm[33], lb[17];
        char *sep = strchr(_wsval, '|');
        if (sep) { *sep = '\0'; strlcpy(nm, _wsval, sizeof(nm)); strlcpy(lb, sep + 1, sizeof(lb)); }
        else     { strlcpy(nm, _wsval, sizeof(nm)); lb[0] = '\0'; }
        config.setBt(nm, lb);                       // санитизация + сохранение
        wrlink::sendBtname(config.store.btname);    // уехало в Wrover, ретрай внутри wrlink
        websocket.text(clientId, "{\"savedbt\":1}");
        return;
      }
*/

      /*
      //алиса: BT-скан эфира (мостик шага 1 -> 2, протокол v1.1) — проброс команды в Wrover.
      //Результаты скана Wrover шлёт сам (BTDEV=.../BTSCAN DONE), rxTask их печатает в монитор.
      //Список устройств в bt.csv — следующий этап шага 2; сейчас просто запускаем и смотрим логи.
      if (strcmp(_wscmd, "btscan") == 0) {
        wrlink::sendBtscan();
        websocket.text(clientId, "{\"btscan\":1}");
        return;
      }
*/
/*
//алиса: BT-скан на Wrover (этап 9, шаги 1–2) — мостик ws -> UART.
      //Перед стартом чистим таблицу и сбрасываем флаг рассылки: новый скан — новый список.
      if (strcmp(_wscmd, "btscan") == 0) {
        wrlink::scanClear();
        s_btListSent = false;
        wrlink::sendBtscan();
        websocket.text(clientId, "{\"btscan\":1}");
        return;
      }
*/

      //алиса (Б, скан в Settings): если Wrover в SINK — сначала рестарт в SOURCE,
      //BTSCAN шлём только после подтверждения роли; если уже SOURCE — сразу.
/*      
      if (strcmp(_wscmd, "btscan") == 0) {
        wrlink::scanClear();
        s_btListSent = false;
        if (wrlink::btoutOn()) {            // <-- СВЕРИТЬ имя флага по wrlink.h
          wrlink::sendBtscan();             // маршрут уже BT_OUT — сканируем без рестарта
        } else {
          s_btScanPending  = true;
          s_btScanSwitched = true;
          s_btScanSwitchMs = millis();
          wrlink::sendBtout(true);          // <-- СВЕРИТЬ имя функции по wrlink.h
        }
        websocket.text(clientId, "{\"btscan\":1}");
        return;
      }
*/
/*
     if (strcmp(_wscmd, "btscan") == 0) {
        wrlink::scanClear();
        s_btListSent = false;
        if (wrlink::btoutOn()) {
          wrlink::sendBtscan();               // BT_OUT уже активен — сканируем сразу
        } else {
          s_btScanPrevSink = (int)audioroute::sink();  // запомнили, куда вернуть
          s_routeSinkPending = 1;             // честный маршрут BT_OUT — reconcile согласен
          s_btScanPending  = true;
          s_btScanSwitched = true;
          s_btScanSwitchMs = millis();
          wrlink::sendBtout(true);
        }
        websocket.text(clientId, "{\"btscan\":1}");
        return;
      }
*/
      if (strcmp(_wscmd, "btscan") == 0) {
        wrlink::scanClear();
        s_btListSent = false;
        if (s_btScanSwitched) {
          s_btScanSwitchMs = millis();        // повторный клик — просто продлеваем окно
        } else {
          s_btScanPrevSink = (int)audioroute::sink();
          s_btScanSwitched = true;
          s_btScanSwitchMs = millis();
          s_routeSinkPending = 1;             // честный маршрут BT_OUT — reconcile согласен
          s_btScanPending  = true;
          wrlink::sendBtout(true);          // если Wrover уже SOURCE — ответит OK без рестарта
        }
        websocket.text(clientId, "{\"btscan\":1}");
        return;
      }



      //алиса: выбор BT-цели по MAC (этап 9, шаг 2) — уезжает в Wrover, ретрай внутри wrlink
      if (strcmp(_wscmd, "btmac") == 0) {
        wrlink::sendBtmac(_wsval);
        websocket.text(clientId, "{\"btmac\":1}");
        return;
      }


      // алиса (Б1): повторная выдача последнего скана — страница перезагрузилась
      // и пропустила одноразовую рассылку
      if (strcmp(_wscmd, "getbtscan") == 0) {
        websocket.text(clientId, strlen(s_btScanJson) ? s_btScanJson : "{\"btscanlist\":[]}");
        return;
      }
/*
      // NetServer::loopлиса (Б1): сохранённые BT-цели. Список шлём по записям: один JSON
      // на все 10 строк не влезает в стековый буфер, каждая запись — отдельно.
      if (strcmp(_wscmd, "getbtlist") == 0) {
        for (uint8_t i = 0; i < config.btCount; i++) {
          char bbuf[160];
          snprintf(bbuf, sizeof(bbuf),
                   "{\"btitem\":{\"mac\":\"%s\",\"name\":\"%s\",\"label\":\"%s\",\"active\":%d}}",
                   config.bttargets[i].mac, config.bttargets[i].name, config.bttargets[i].label,
                   strcasecmp(config.store.btmac, config.bttargets[i].mac) == 0 ? 1 : 0);
          websocket.text(clientId, bbuf);
        }
        char ebuf[24];
        snprintf(ebuf, sizeof(ebuf), "{\"btend\":%u}", config.btCount);
        websocket.text(clientId, ebuf);
        return;
      }
*/
      // алиса (Б1): сохранённые BT-цели. Список шлём по записям: одна запись — один JSON.
      if (strcmp(_wscmd, "getbtlist") == 0) {
        for (uint8_t i = 0; i < config.btCount; i++) {
          char bbuf[180];
          bool active = (config.bttargets[i].role[0] == '\0' &&
                         strcasecmp(config.store.btmac, config.bttargets[i].mac) == 0);
          snprintf(bbuf, sizeof(bbuf),
                   "{\"btitem\":{\"mac\":\"%s\",\"name\":\"%s\",\"label\":\"%s\",\"role\":\"%s\",\"active\":%d}}",
                   config.bttargets[i].mac, config.bttargets[i].name, config.bttargets[i].label,
                   config.bttargets[i].role, active ? 1 : 0);
          websocket.text(clientId, bbuf);
        }
        char ebuf[24];
        snprintf(ebuf, sizeof(ebuf), "{\"btend\":%u}", config.btCount);
        websocket.text(clientId, ebuf);
        return;
      }

      /*
      // алиса (Б1): добавить/обновить цель: "mac|имя|лейбл" (имя и лейбл могут быть пустыми)
      if (strcmp(_wscmd, "btadd") == 0) {
        char m[18], n[33], l[16];
        char *sep = strchr(_wsval, '|');
        if (sep) {
          *sep = '\0';
          char *sep2 = strchr(sep + 1, '|');
          if (sep2) { *sep2 = '\0'; strlcpy(n, sep + 1, sizeof(n)); strlcpy(l, sep2 + 1, sizeof(l)); }
          else      { strlcpy(n, sep + 1, sizeof(n)); l[0] = '\0'; }
        } else { strlcpy(m, _wsval, sizeof(m)); n[0] = '\0'; l[0] = '\0'; }
        strlcpy(m, _wsval, sizeof(m));
        for (char* p = m; *p; p++) *p = tolower(*p);
        bool ok = (strlen(m) == 17) && config.btAdd(m, n, l);
        websocket.text(clientId, ok ? "{\"btadded\":1}" : "{\"btadded\":0}");
        return;
      }
      // алиса (Б1): удалить цель по MAC
      if (strcmp(_wscmd, "btdel") == 0) {
        config.btDel(_wsval);
        websocket.text(clientId, "{\"btdel\":1}");
        return;
      }
      // алиса (Б1): сделать цель активной: "mac|имя|лейбл" — store + уезжает в Wrover.
      // Реальный коннект по MAC — шаг Б2, пока Wrover только запоминает цель в NVS.
      if (strcmp(_wscmd, "btconn") == 0) {
        char m[18], n[33], l[16];
        char *sep = strchr(_wsval, '|');
        if (sep) {
          *sep = '\0';
          char *sep2 = strchr(sep + 1, '|');
          if (sep2) { *sep2 = '\0'; strlcpy(n, sep + 1, sizeof(n)); strlcpy(l, sep2 + 1, sizeof(l)); }
          else      { strlcpy(n, sep + 1, sizeof(n)); l[0] = '\0'; }
        } else { strlcpy(m, _wsval, sizeof(m)); n[0] = '\0'; l[0] = '\0'; }
        strlcpy(m, _wsval, sizeof(m));
        for (char* p = m; *p; p++) *p = tolower(*p);
        if (config.setBtActive(m, n, l) || strlen(config.store.btmac) == 17) {
          wrlink::sendBtmac(config.store.btmac);
          wrlink::sendBtconn(config.store.btmac);  // Б2: и сразу коннект, не только запомнить

          websocket.text(clientId, "{\"btconn\":1}");
        } else {
          websocket.text(clientId, "{\"btconn\":0}");
        }
        return;
      }
*/
      // алиса (Б1/И13): добавить/обновить цель: "mac|имя|лейбл|role"
      // (4-й сегмент: пусто = выходная, "in" = входная; 2–3 сегмента тоже допустимы)
      if (strcmp(_wscmd, "btadd") == 0) {
        char m[18], n[33], l[16], r[5];
        n[0] = '\0'; l[0] = '\0'; r[0] = '\0';
        char *sep = strchr(_wsval, '|');
        if (sep) {
          *sep = '\0';
          char *sep2 = strchr(sep + 1, '|');
          if (sep2) {
            *sep2 = '\0';
            strlcpy(n, sep + 1, sizeof(n));
            char *sep3 = strchr(sep2 + 1, '|');
            if (sep3) { *sep3 = '\0'; strlcpy(l, sep2 + 1, sizeof(l)); strlcpy(r, sep3 + 1, sizeof(r)); }
            else      { strlcpy(l, sep2 + 1, sizeof(l)); }
          } else { strlcpy(n, sep + 1, sizeof(n)); }
        }
        strlcpy(m, _wsval, sizeof(m));
        for (char* p = m; *p; p++) *p = tolower(*p);
        bool ok = (strlen(m) == 17) && config.btAdd(m, n, l, r);
        websocket.text(clientId, ok ? "{\"btadded\":1}" : "{\"btadded\":0}");
        return;
      }
      // алиса (Б1/И13): удалить цель по MAC+роль ("mac|role", роль может отсутствовать)
      if (strcmp(_wscmd, "btdel") == 0) {
        char m[18], r[5];
        r[0] = '\0';
        char *sep = strchr(_wsval, '|');
        if (sep) { *sep = '\0'; strlcpy(m, _wsval, sizeof(m)); strlcpy(r, sep + 1, sizeof(r)); }
        else     { strlcpy(m, _wsval, sizeof(m)); }
        for (char* p = m; *p; p++) *p = tolower(*p);
        config.btDel(m, r);
        websocket.text(clientId, "{\"btdel\":1}");
        return;
      }
      // алиса (Б1/И13): сделать цель активной: "mac|имя|лейбл|role".
      // Активной может быть только выходная цель; "in" — заглушка И13, отказ.
      if (strcmp(_wscmd, "btconn") == 0) {
        char m[18], n[33], l[16], r[5];
        n[0] = '\0'; l[0] = '\0'; r[0] = '\0';
        char *sep = strchr(_wsval, '|');
        if (sep) {
          *sep = '\0';
          char *sep2 = strchr(sep + 1, '|');
          if (sep2) {
            *sep2 = '\0';
            strlcpy(n, sep + 1, sizeof(n));
            char *sep3 = strchr(sep2 + 1, '|');
            if (sep3) { *sep3 = '\0'; strlcpy(l, sep2 + 1, sizeof(l)); strlcpy(r, sep3 + 1, sizeof(r)); }
            else      { strlcpy(l, sep2 + 1, sizeof(l)); }
          } else { strlcpy(n, sep + 1, sizeof(n)); }
        }
        strlcpy(m, _wsval, sizeof(m));
        for (char* p = m; *p; p++) *p = tolower(*p);
        bool isIn = (strcasecmp(r, "in") == 0);
        bool ok = !isIn && (config.setBtActive(m, n, l) || strlen(config.store.btmac) == 17);
        if (ok) {
          wrlink::sendBtmac(config.store.btmac);
          wrlink::sendBtconn(config.store.btmac);  // Б2: коннект сразу, не только запомнить
        }
        websocket.text(clientId, ok ? "{\"btconn\":1}" : "{\"btconn\":0}");
        return;
      }



      if (strcmp(_wscmd, "setsource") == 0) { s_routeSrcPending  = atoi(_wsval); return; }
      if (strcmp(_wscmd, "setsink")   == 0) { s_routeSinkPending = atoi(_wsval); return; }
//      if (strcmp(_wscmd, "mute") == 0) audioroute::setMuted(atoi(_wsval) == 1);
      if (strcmp(_wscmd, "mute") == 0) { audioroute::setMuted(atoi(_wsval) == 1); requestOnChange(MUTE, 0); }

      //алиса: wifi scan (шаг Б2) — запуск скана эфира; WiFi.scanNetworks(true) — асинхронно,
      // задачи не блокируем, результат забираем в NetServer::loop()
      if (strcmp(_wscmd, "wifiscan") == 0) {
        s_wifiScanActive = true;
        WiFi.scanNetworks(true, false);
        return;
      }
      //алиса: wifi (шаг Б2) — текущая сеть для подсветки в списке сохранённых
      if (strcmp(_wscmd, "getwificur") == 0) {
        char cbuf[80]; // локальный буфер: wsBuf занят очередью в другой задаче
        String cur = WiFi.SSID(); cur.replace("\"", "'");
        snprintf(cbuf, sizeof(cbuf), "{\"wificur\": \"%s\"}", cur.c_str());
        websocket.text(clientId, cbuf);
        return;
      }
      //алиса: wifi (шаг Б2) — сохранение списка с последующим ребутом (Save & Reboot)
      if (strcmp(_wscmd, "wifireboot") == 0) { s_wifiSaveReboot = true; return; }

      //алиса: пауза воспроизведения на время страницы настроек
      /*
      if (strcmp(_wscmd, "setts") == 0) {
        if (strcmp(_wsval, "OPEN") == 0 && !s_settingsOpen) {
          s_settingsOpen = true;
          s_settingsClient = clientId;    // запомнили, чья страница открыта
          s_settingsReq = 0;              // применится в applyPending()
        } else if (strcmp(_wsval, "CLOSE") == 0 && s_settingsOpen) {
          s_settingsOpen = false;
          s_settingsReq = 1;
        }
        return;
      }
*/
      if (strcmp(_wscmd, "setts") == 0) {
        if (strcmp(_wsval, "OPEN") == 0) {
          s_settingsClient = clientId;      // перепривязываемся к актуальному сокету
          s_settingsResumeAt = 0;           // отложенный возврат отменён — страница жива
          if (!s_settingsOpen) {            // паузу ставим только при первом OPEN
            s_settingsOpen = true;
            s_settingsReq = 0;
          }
        } else if (strcmp(_wsval, "CLOSE") == 0 && s_settingsOpen) {
          s_settingsOpen = false;
          s_settingsResumeAt = 0;
          s_settingsReq = 1;
        }
        return;
      }


//      if(cmd.exec(_wscmd, _wsval, clientId)){
      // алиса (И13): сброс списка BT-целей — перехватываем до cmd.exec,
      // чтобы не трогать commandhandler (у wifi свой путь через ребут)
      if (strcmp(_wscmd, "reset") == 0 && strcmp(_wsval, "bt") == 0) {
        config.btReset();
        websocket.text(clientId, "{\"btreset\":1}");
        return;
      }

      if(cmd.exec(_wscmd, _wsval, clientId)){

        return;
      }
    }
  }
}

void NetServer::getPlaylist(uint8_t clientId) {
  sprintf(nsBuf, "{\"file\": \"http://%s%s\"}", config.ipToStr(WiFi.localIP()), PLAYLIST_PATH);
  if (clientId == 0) { websocket.textAll(nsBuf); } else { websocket.text(clientId, nsBuf); }
}

int NetServer::_readPlaylistLine(File &file, char * line, size_t size){
  int bytesRead = file.readBytesUntil('\n', line, size);
  if(bytesRead>0){
    line[bytesRead] = 0;
    if(line[bytesRead-1]=='\r') line[bytesRead-1]=0;
  }
  return bytesRead;
}

bool NetServer::importPlaylist() {
  if(config.getMode()==PM_SDCARD) return false;
  //player.sendCommand({PR_STOP, 0});
  File tempfile = SPIFFS.open(TMP_PATH, "r");
  if (!tempfile) {
    return false;
  }
  char linePl[BUFLEN*3];
  int sOvol;
  _readPlaylistLine(tempfile, linePl, sizeof(linePl)-1);
  if (config.parseCSV(linePl, nsBuf, nsBuf2, sOvol)) {
    tempfile.close();
    SPIFFS.rename(TMP_PATH, PLAYLIST_PATH);
    requestOnChange(PLAYLISTSAVED, 0);
    return true;
  }
  if (config.parseJSON(linePl, nsBuf, nsBuf2, sOvol)) {
    File playlistfile = SPIFFS.open(PLAYLIST_PATH, "w");
    snprintf(linePl, sizeof(linePl)-1, "%s\t%s\t%d", nsBuf, nsBuf2, 0);
    playlistfile.println(linePl);
    while (tempfile.available()) {
      _readPlaylistLine(tempfile, linePl, sizeof(linePl)-1);
      if (config.parseJSON(linePl, nsBuf, nsBuf2, sOvol)) {
        snprintf(linePl, sizeof(linePl)-1, "%s\t%s\t%d", nsBuf, nsBuf2, 0);
        playlistfile.println(linePl);
      }
    }
    playlistfile.flush();
    playlistfile.close();
    tempfile.close();
    SPIFFS.remove(TMP_PATH);
    requestOnChange(PLAYLISTSAVED, 0);
    return true;
  }
  tempfile.close();
  SPIFFS.remove(TMP_PATH);
  return false;
}

void NetServer::requestOnChange(requestType_e request, uint8_t clientId) {
  if(nsQueue==NULL) return;
  nsRequestParams_t nsrequest;
  nsrequest.type = request;
  nsrequest.clientId = clientId;
  xQueueSend(nsQueue, &nsrequest, NSQ_SEND_DELAY);
}

void NetServer::resetQueue(){
  if(nsQueue!=NULL) xQueueReset(nsQueue);
}

void handleUpload(AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final) {
  static int freeSpace = 0;
  if(request->url()=="/upload"){
    /*
    if (!index) {
      if(filename!="tempwifi.csv"){
        //player.sendCommand({PR_STOP, 0});
        if(SPIFFS.exists(PLAYLIST_PATH)) SPIFFS.remove(PLAYLIST_PATH);
        if(SPIFFS.exists(INDEX_PATH)) SPIFFS.remove(INDEX_PATH);
        if(SPIFFS.exists(PLAYLIST_SD_PATH)) SPIFFS.remove(PLAYLIST_SD_PATH);
        if(SPIFFS.exists(INDEX_SD_PATH)) SPIFFS.remove(INDEX_SD_PATH);
      }
    //  freeSpace = (float)SPIFFS.totalBytes()/100*68-SPIFFS.usedBytes();
    //алиса: wifi.csv — крошечный файл, не завязываемся на свободное место SPIFFS
      freeSpace = (filename == "tempwifi.csv") ? 100000 :
                  (float)SPIFFS.totalBytes()/100*68 - SPIFFS.usedBytes();

      request->_tempFile = SPIFFS.open(TMP_PATH , "w");
    }else{
 */
 if (!index) {
      //алиса (PL-01 v3): тип импорта определяем по параметру запроса,
      // не по имени файла — браузер мог назвать его как угодно ("wifi (13).csv")
      String type = "";
      if (request->hasParam("type")) type = request->getParam("type")->value();
      type.toLowerCase();
      bool isPlaylist;
      if (type == "wifi" || type == "bt")       isPlaylist = false;
      else if (type == "playlist")              isPlaylist = true;
      else {                                    //алиса: фолбэк для старых клиентов/curl
        String fname = filename; fname.toLowerCase();
        isPlaylist = (fname.indexOf("playlist") >= 0);
      }
      if (isPlaylist) {
        if(SPIFFS.exists(PLAYLIST_PATH)) SPIFFS.remove(PLAYLIST_PATH);
        if(SPIFFS.exists(INDEX_PATH)) SPIFFS.remove(INDEX_PATH);
        if(SPIFFS.exists(PLAYLIST_SD_PATH)) SPIFFS.remove(PLAYLIST_SD_PATH);
        if(SPIFFS.exists(INDEX_SD_PATH)) SPIFFS.remove(INDEX_SD_PATH);
        freeSpace = (float)SPIFFS.totalBytes()/100*68 - SPIFFS.usedBytes();
      } else {
        freeSpace = 100000;   //алиса: служебные csv — место не проверяем
      }
      request->_tempFile = SPIFFS.open(TMP_PATH, "w");
    }else{


    }
    if (len) {
      if(freeSpace>index+len){
        request->_tempFile.write(data, len);
      }
    }
    if (final) {
      request->_tempFile.close();
      Serial.printf("##[BOOT]#\tupload done: %s, %u bytes\n", filename.c_str(), (unsigned)(index + len));
      freeSpace = 0;
    }
  }else if(request->url()=="/update"){
    if (!index) {
      int target = (request->getParam("updatetarget", true)->value() == "spiffs") ? U_SPIFFS : U_FLASH;
      Serial.printf("Update Start: %s\n", filename.c_str());
      player.sendCommand({PR_STOP, 0});
      display.putRequest(NEWMODE, UPDATING);
      if (!Update.begin(UPDATE_SIZE_UNKNOWN, target)) {
        Update.printError(Serial);
        request->send(200, "text/html", updateError());
      }
    }
    if (!Update.hasError()) {
      if (Update.write(data, len) != len) {
        Update.printError(Serial);
        request->send(200, "text/html", updateError());
      }
    }
    if (final) {
      if (Update.end(true)) {
        Serial.printf("Update Success: %uB\n", index + len);
      } else {
        Update.printError(Serial);
        request->send(200, "text/html", updateError());
      }
    }
  }else{ // "/webboard"
    DBGVB("File: %s, size:%u bytes, index: %u, final: %s\n", filename.c_str(), len, index, final?"true":"false");
    if (!index) {
      player.sendCommand({PR_STOP, 0});
      String spath = "/www/";
      if(filename=="playlist.csv" || filename=="wifi.csv") spath = "/data/";
      request->_tempFile = SPIFFS.open(spath + filename , "w");
    }
    if (len) {
      request->_tempFile.write(data, len);
    }
    if (final) {
      request->_tempFile.close();
      if(filename=="playlist.csv") config.indexPlaylist();
    }
  }
}

void onWsEvent(AsyncWebSocket *server, AsyncWebSocketClient *client, AwsEventType type, void *arg, uint8_t *data, size_t len) {
  switch (type) {
    case WS_EVT_CONNECT: /*netserver.requestOnChange(STARTUP, client->id()); */if (config.store.audioinfo) Serial.printf("[WEBSOCKET] client #%lu connected from %s\n", client->id(), config.ipToStr(client->remoteIP())); break;
//    case WS_EVT_DISCONNECT: if (config.store.audioinfo) Serial.printf("[WEBSOCKET] client #%lu disconnected\n", client->id()); break;
    case WS_EVT_DISCONNECT:
        if (config.store.audioinfo) Serial.printf("[WEBSOCKET] client #%lu disconnected\n", client->id());
        //алиса: страница настроек не прислала CLOSE — снимаем паузу принудительно
        //if (s_settingsOpen) { s_settingsOpen = false; s_settingsReq = 1; }
        //if (s_settingsOpen && client->id() == s_settingsClient) { s_settingsOpen = false; s_settingsReq = 1; }
         if (s_settingsOpen && client->id() == s_settingsClient) {
          //алиса: не возвращаем звук сразу — настройки мог открыть новый сокет.
          // Даём 3 секунды на переподключение; не вернулся — значит вкладка закрыта.
          s_settingsResumeAt = millis() + 3000;
        }
        
        
        break;
    case WS_EVT_DATA: netserver.onWsMessage(arg, data, len, client->id()); break;
    case WS_EVT_PONG:
    case WS_EVT_ERROR:
      break;
  }
}
void handleNotFound(AsyncWebServerRequest * request) {
#if defined(HTTP_USER) && defined(HTTP_PASS)
  if(network.status == CONNECTED)
    if (request->url() == "/logout") {
      request->send(401);
      return;
    }
    if (!request->authenticate(HTTP_USER, HTTP_PASS)) {
      return request->requestAuthentication();
    }
#endif
  if(request->url()=="/emergency") { request->send_P(200, "text/html", emergency_form); return; }
  if(request->method() == HTTP_POST && request->url()=="/webboard" && config.emptyFS) { request->redirect("/"); ESP.restart(); return; }
  if (request->method() == HTTP_GET) {
    DBGVB("[%s] client ip=%s request of %s", __func__, config.ipToStr(request->client()->remoteIP()), request->url().c_str());
    if (strcmp(request->url().c_str(), PLAYLIST_PATH) == 0 || 
        strcmp(request->url().c_str(), SSIDS_PATH) == 0 || 
        strcmp(request->url().c_str(), BTLIST_PATH) == 0 ||   // алиса (Б1): Export
        strcmp(request->url().c_str(), INDEX_PATH) == 0 || 
        strcmp(request->url().c_str(), TMP_PATH) == 0 || 
        strcmp(request->url().c_str(), PLAYLIST_SD_PATH) == 0 || 
        strcmp(request->url().c_str(), INDEX_SD_PATH) == 0) {
#ifdef MQTT_ROOT_TOPIC
      if (strcmp(request->url().c_str(), PLAYLIST_PATH) == 0) while (mqttplaylistblock) vTaskDelay(5);
#endif
      if(strcmp(request->url().c_str(), PLAYLIST_PATH) == 0 && config.getMode()==PM_SDCARD){
        netserver.chunkedHtmlPage("application/octet-stream", request, PLAYLIST_SD_PATH);
      }else{
        netserver.chunkedHtmlPage("application/octet-stream", request, request->url().c_str());
      }
      return;
    }// if (strcmp(request->url().c_str(), PLAYLIST_PATH) == 0 || 
  }// if (request->method() == HTTP_GET)
  
  if (request->method() == HTTP_POST) {
    if(request->url()=="/webboard"){ request->redirect("/"); return; } // <--post files from /data/www
    if(request->url()=="/upload"){ // <--upload playlist.csv or wifi.csv
      if (request->hasParam("plfile", true, true)) {
        netserver.importRequest = IMPL;
        request->send(200);
      } else if (request->hasParam("wifile", true, true)) {
        netserver.importRequest = IMWIFI;
        request->send(200);
      } else if (request->hasParam("btfile", true, true)) {
        //алиса (Б1): импорт bt.csv
        netserver.importRequest = IMBT;
        request->send(200);
      } else {
        request->send(404);
      }
      return;
    }
    if(request->url()=="/update"){ // <--upload firmware
      shouldReboot = !Update.hasError();
      AsyncWebServerResponse *response = request->beginResponse(200, "text/plain", shouldReboot ? "OK" : updateError());
      response->addHeader("Connection", "close");
      request->send(response);
      return;
    }
  }// if (request->method() == HTTP_POST)
  
  if (request->url() == "/favicon.ico") {
    request->send(200, "image/x-icon", "data:,");
    return;
  }
  if (request->url() == "/variables.js") {
//    sprintf (netserver.nsBuf, "var yoVersion='%s';\nvar formAction='%s';\nvar playMode='%s';\n", YOVERSION, (network.status == CONNECTED && !config.emptyFS)?"webboard":"", (network.status == CONNECTED)?"player":"ap");
    sprintf (netserver.nsBuf, "var yoVersion='%s';\nvar yoBuild='%s';\nvar formAction='%s';\nvar playMode='%s';\n",
        YOVERSION, RELEASE_TAG,
    (network.status == CONNECTED && !config.emptyFS)?"webboard":"",
    (network.status == CONNECTED)?"player":"ap");
    request->send(200, "text/html", netserver.nsBuf);
    return;
  }

/*
  if (strcmp(request->url().c_str(), "/settings.html") == 0 || strcmp(request->url().c_str(), "/update.html") == 0 || strcmp(request->url().c_str(), "/ir.html") == 0){
    //request->send_P(200, "text/html", index_html);
    AsyncWebServerResponse *response = request->beginResponse_P(200, "text/html", index_html);
    response->addHeader("Cache-Control","max-age=31536000");
    request->send(response);
    return;
*/
//if (strcmp(request->url().c_str(), "/settings.html") == 0 || strcmp(request->url().c_str(), "/update.html") == 0 || strcmp(request->url().c_str(), "/ir.html") == 0){
if (strcmp(request->url().c_str(), "/settings.html") == 0 || strcmp(request->url().c_str(), "/update.html") == 0 || strcmp(request->url().c_str(), "/ir.html") == 0 || strcmp(request->url().c_str(), "/routes.html") == 0){
    //алиса: /routes.html — страница Tune, отдаём ту же оболочку index

    if (SPIFFS.exists("/www/index.html")) {
      AsyncWebServerResponse *response = request->beginResponse(SPIFFS, "/www/index.html", "text/html");
      response->addHeader("Cache-Control", "no-cache");
      request->send(response);
    } else {
      AsyncWebServerResponse *response = request->beginResponse_P(200, "text/html", index_html);
      response->addHeader("Cache-Control", "no-cache");
      request->send(response);
    }
    return;

}
  if (request->method() == HTTP_GET && request->url() == "/webboard") {
    request->send_P(200, "text/html", emptyfs_html);
    return;
  }
  Serial.print("Not Found: ");
  Serial.println(request->url());
  request->send(404, "text/plain", "Not found");
}

void handleIndex(AsyncWebServerRequest * request) {
  if(config.emptyFS){
    if(request->url()=="/" && request->method() == HTTP_GET ) { request->send_P(200, "text/html", emptyfs_html); return; }
    if(request->url()=="/" && request->method() == HTTP_POST) {
      if(request->arg("ssid")!="" && request->arg("pass")!=""){
        netserver.nsBuf[0]='\0';
//алиса
//        snprintf(netserver.nsBuf, sizeof(netserver.nsBuf), "%s\t%s", request->arg("ssid").c_str(), request->arg("pass").c_str());
  // было:
  // snprintf(netserver.nsBuf, sizeof(netserver.nsBuf), "%s\t%s",
  //     request->arg("ssid").c_str(), request->arg("pass").c_str());
  // ИЗМЕНЕНО: добавили третью колонку — дескриптор.
  // Если поля label в форме нет, arg() вернёт "" и получится хвост "ssid\tpass\t" —
  // новый parseSsid это корректно съест (label останется пустым).
  snprintf(netserver.nsBuf, sizeof(netserver.nsBuf), "%s\t%s\t%s",
      request->arg("ssid").c_str(),
      request->arg("pass").c_str(),
      request->arg("label").c_str());
//Одно косвенное место: глянь в netserver.h, что nsBuf вмещает хотя бы ~90 символов — новая строка максимально занимает 85. Скорее всего, там запас есть (в буфер пишутся и строки плейлиста), но проверить стоит.      
        
        request->redirect("/");
        config.saveWifiFromNextion(netserver.nsBuf);
        return;
      }
      request->redirect("/"); 
      ESP.restart();
      return;
    }
    Serial.print("Not Found: ");
    Serial.println(request->url());
    request->send(404, "text/plain", "Not found");
    return;
  } // end if(config.emptyFS)
#if defined(HTTP_USER) && defined(HTTP_PASS)
  if(network.status == CONNECTED)
    if (!request->authenticate(HTTP_USER, HTTP_PASS)) {
      return request->requestAuthentication();
    }
#endif
  if (strcmp(request->url().c_str(), "/") == 0 && request->params() == 0) {

/*
    if(network.status == CONNECTED) {
      AsyncWebServerResponse *response = request->beginResponse_P(200, "text/html", index_html);
      response->addHeader("Cache-Control","max-age=31536000");
      request->send(response);
      //request->send_P(200, "text/html", index_html); 
*/
   if(network.status == CONNECTED) {
      if (SPIFFS.exists("/www/index.html")) {
        AsyncWebServerResponse *response = request->beginResponse(SPIFFS, "/www/index.html", "text/html");
        response->addHeader("Cache-Control", "no-cache");
        request->send(response);
      } else {
        AsyncWebServerResponse *response = request->beginResponse_P(200, "text/html", index_html);
        response->addHeader("Cache-Control", "no-cache");
        request->send(response);
      }



    } else request->redirect("/settings.html");
    return;
  }
  if(network.status == CONNECTED){
    int paramsNr = request->params();
    if(paramsNr==1){
      AsyncWebParameter* p = request->getParam(0);
      if(cmd.exec(p->name().c_str(),p->value().c_str())) {
        if(p->name()=="reset" || p->name()=="clearspiffs") request->redirect("/");
        if(p->name()=="clearspiffs") { delay(100); ESP.restart(); }
        request->send(200, "text/plain", "");
        return;
      }
    }
    if (request->hasArg("trebble") && request->hasArg("middle") && request->hasArg("bass")) {
      config.setTone(request->getParam("bass")->value().toInt(), request->getParam("middle")->value().toInt(), request->getParam("trebble")->value().toInt());
      request->send(200, "text/plain", "");
      return;
    }
    if (request->hasArg("sleep")) {
      int sford = request->getParam("sleep")->value().toInt();
      int safterd = request->hasArg("after")?request->getParam("after")->value().toInt():0;
      if(sford > 0 && safterd >= 0){ request->send(200, "text/plain", ""); config.sleepForAfter(sford, safterd); return; }
    }
    request->send(404, "text/plain", "Not found");
    
  }else{
    request->send(404, "text/plain", "Not found");
  }
}
