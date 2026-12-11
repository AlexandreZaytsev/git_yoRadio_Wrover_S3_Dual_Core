#include "Arduino.h"
#include "core/options.h"
#include "core/config.h"
#include "pluginsManager/pluginsManager.h"
#include "core/telnet.h"
#include "core/player.h"
#include "core/display.h"
#include "core/network.h"
#include "core/netserver.h"
#include "core/controls.h"
#include "core/audioroute.h"
#include "core/wrlink.h"
#include "core/mqtt.h"
#include "core/optionschecker.h"
#include "core/timekeeper.h"
#ifdef USE_NEXTION
#include "src/displays/nextion.h"
#endif

#include "core/ampmute.h"          //mute усилителя

#if USE_OTA
#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
#include <NetworkUdp.h>
#else
#include <WiFiUdp.h>
#endif
#include <ArduinoOTA.h>
#endif

#if DSP_HSPI || TS_HSPI || VS_HSPI
SPIClass  SPI2(HSPI);
#endif

extern __attribute__((weak)) void yoradio_on_setup();

#if USE_OTA
void setupOTA(){
  if(strlen(config.store.mdnsname)>0)
    ArduinoOTA.setHostname(config.store.mdnsname);
#ifdef OTA_PASS
  ArduinoOTA.setPassword(OTA_PASS);
#endif
  ArduinoOTA
    .onStart([]() {
      player.sendCommand({PR_STOP, 0});
      display.putRequest(NEWMODE, UPDATING);
      telnet.printf("Start OTA updating %s\n", ArduinoOTA.getCommand() == U_FLASH?"firmware":"filesystem");
    })
    .onEnd([]() {
      telnet.printf("\nEnd OTA update, Rebooting...\n");
      ESP.restart();
    })
    .onProgress([](unsigned int progress, unsigned int total) {
      telnet.printf("Progress OTA: %u%%\r", (progress / (total / 100)));
    })
    .onError([](ota_error_t error) {
      telnet.printf("Error[%u]: ", error);
      if (error == OTA_AUTH_ERROR) {
        telnet.printf("Auth Failed\n");
      } else if (error == OTA_BEGIN_ERROR) {
        telnet.printf("Begin Failed\n");
      } else if (error == OTA_CONNECT_ERROR) {
        telnet.printf("Connect Failed\n");
      } else if (error == OTA_RECEIVE_ERROR) {
        telnet.printf("Receive Failed\n");
      } else if (error == OTA_END_ERROR) {
        telnet.printf("End Failed\n");
      }
    });
  ArduinoOTA.begin();
}
#endif

void setup() {
  Serial.begin(115200);

/* ---------- Гашение встроенного RGB-LED — только для S3 ---------- */
#if defined(ENV_ESP32_WROVER_KIT)
  /* Wrover: встроенного RGB-LED (WS2812) нет — ничего не делаем */
//#elif defined(ENV_ESP32_S3_DEVKITC_1_ALT)
#elif defined(ENV_ESP32_S3_DEVKITC_1_ALT) || defined(ENV_ESP32_S3_KIT)
  /* Гасим WS2812 на GPIO48: нулевой кадр + удержание линии в LOW,
     чтобы светодиод не защёлкивал наводки с «висящего» пина */

// Было: 
//        neopixelWrite(48, 0, 0, 0);
// Стало: 
  rgbLedWrite(48, 0, 0, 0);     //гасим
  pinMode(48, OUTPUT);
  digitalWrite(48, LOW);
//  Serial.println("[RGB] off GPIO48");
//  rgbLedWrite(48, 0, 255, 0);   // ждём зелёный
#endif

  ampMute.init(AMP_MUTE_GPIO);     // ДО ветвления, до раннего return в AP-режиме

  if(REAL_LEDBUILTIN!=255) pinMode(REAL_LEDBUILTIN, OUTPUT);
  if (yoradio_on_setup) yoradio_on_setup();
  pm.on_setup();
  config.init();
  display.init();
  player.init();
  network.begin();
  if (network.status != CONNECTED && network.status!=SDREADY) {
    netserver.begin();
    initControls();
    display.putRequest(DSP_START);
    while(!display.ready()) delay(10);
    return;
  }
  if(SDC_CS!=255) {
    display.putRequest(WAITFORSD, 0);
    Serial.print("##[BOOT]#\tSD search\t");
  }
  config.initPlaylistMode();
  
  //автостарт источника после загрузки: audioroute::begin() по сохранённому режиму».)
  audioroute::begin();   // восстановить маршрут из конфига, сверить с реальностью (SD есть/нет)
  
  netserver.begin();
  telnet.begin();
  initControls();
  display.putRequest(DSP_START);
  while(!display.ready()) delay(10);
  #ifdef MQTT_ROOT_TOPIC
    mqttInit();
  #endif
  #if USE_OTA
    setupOTA();
  #endif
  if (config.getMode()==PM_SDCARD) player.initHeaders(config.station.url);
  player.lockOutput=false;
  if (config.store.smartstart == 1) {
    player.sendCommand({PR_PLAY, config.lastStation()});
  }
  pm.on_end_setup();
}


void loop() {
  ampMute.loop();          // мьют усилителя — по состоянию плеера
  
    netserver.applyPending();   // маршруты и смена режима — только здесь, в главной задаче
    timekeeper.loop1();
 
// этап 9, шаг 4: метаданные BT -> полоса станции + строки трека.
  // Только из главной задачи; применяем только если источник — BT.
  // Верхняя полоса (_meta) показывает config.station.name — кладём туда
  // артиста; TITLE от телефона уже вида «Артист - Трек», _title() разрежет
  // его на ARTIST (title1) и ТРЕК (title2) — как в SD-режиме.
  if (wrlink::metaPending() && audioroute::source() == audioroute::AudioSource::BT) {
    const char* art = wrlink::metaArtist();
    const char* tit = wrlink::metaTitle();
    
//    strlcpy(config.station.name, art[0] ? art : tit, sizeof(config.station.name));
    strlcpy(config.station.name, art[0] ? art : "Bluetooth", sizeof(config.station.name));

    // срезаем префикс "АРТИСТ - " из TITLE: title1 = трек, дубликата нет
    const char* t = tit;
    if (art[0]) {
      size_t alen = strlen(art);
      if (!strncmp(t, art, alen) && !strncmp(t + alen, " - ", 3)) t += alen + 3;
    }
    strlcpy(config.station.title, t, sizeof(config.station.title));
    display.putRequest(NEWSTATION);
    display.putRequest(NEWTITLE);
    display.putRequest(DSPSRC);   // перерисовать бейдж+квадрат ПОСЛЕ перерисовки строк


    wrlink::metaTaken();
  }
  // этап 9, шаг 4: индикатор BT_OUT в футере — реакция на смену роли Wrover
  if (wrlink::btoutChanged()) display.putRequest(DSPSINK);
 
  //  timekeeper.loop1();
 
    telnet.loop();
  if (network.status == CONNECTED || network.status==SDREADY) {
    player.loop();

#if USE_OTA
    ArduinoOTA.handle();
#endif
  }
  
  loopControls();

  #ifdef NETSERVER_LOOP1
    netserver.loop();
  #endif
}

#include "core/audiohandlers.h"
