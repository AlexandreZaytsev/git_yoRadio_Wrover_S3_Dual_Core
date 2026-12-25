// ============================================================
// main.cpp — этап 9 (шаг 4): Wrover, два режима роли
// (совмещает тест 04 [SINK] и тест 05 [SOURCE] в одной прошивке)
//
//   SINK (по умолчанию, как тест 04):
//     телефон --A2DP--> кольцо (адаптация) --> I2S_NUM_0 SLAVE|TX --> S3 DIN(47)
//   SOURCE (маршрут BT_OUT, как тест 05):
//     S3 DOUT(45) --> I2S_NUM_1 SLAVE|RX --> кольцо --> ASRC --> A2DP source --> колонка
//
// Роли несовместимы — активна ровно одна. Переключение по UART от S3,
// протокол v1.2: PING/PONG, BTOUT 1/0, STAT, EVT MODE=SRC/SINK,
// BTNAME=<имя> (ACK «OK BTNAME <имя>»), BTMAC=<mac> (ACK «OK BTMAC <mac>»),
// BTCONN=<mac> (ACK «OK BTCONN <mac>» / «ERR BTCONN»), BTSCAN=1 (v1.1),
// CONN=1/0 — событие коннекта/разрыва A2DP (Б2 v1.2, Wrover -> S3, без ACK).

// Переключение — рестартом (горячее падает в btc_av_is_connected):
// роль в RTC_NOINIT-памяти переживает ESP.restart(), чистится питанием.
// Такты шины всегда от S3 — роли I2S не меняются в обоих режимах.
// В SOURCE-режиме тракт в S3 (I2S_NUM_0) продолжает кормить тишиной.
// ASRC: приток с частотой станции (44,1 или 48 кГц), BT-стек шлёт 44,1 кГц —
// дробный шаг чтения из кольца с линейной интерполяцией. Шаг засевается
// по притоку до коннекта, автоподстраивается регулятором уровня кольца
// (цель 2048) и мгновенно пересеивается при смене частоты станции
// (2 окна подряд с отклонением >2%).
//
// ШАГ 4: имя BT-цели настраивается из вебморды S3. Приём BTNAME= — в любой
// роли (сохранение без рестарта), применение — при следующем старте
// a2dp_source: Bluedroid берёт имя до старта стека, смена на лету не работает.
// Хранение — Preferences (NVS, namespace btsrc), переживает питание;
// фолбэк при пустом NVS — SRC_BT_DEFAULT ("Mifa_A20").
//
// ПРОТОКОЛ v1.1 (BT-скан эфира): S3 шлёт BTSCAN=1 -> GAP-дискавери
// ~10 с (8 слотов по 1.28 с), только в SOURCE и только когда скан не идёт.
// Найденные устройства копятся в таблицу (дедуп по MAC, максимум 16),
// uartTask выгружает их строками BTDEV=MAC|имя (имя может быть пустым),
// в конце — BTSCAN DONE n. Скан параллельно стримингу — возможны
// краткие подрывы звука (в бою: два скана поверх активного коннекта
// без разрыва потока). BTMAC=xx:xx:xx:xx:xx:xx — MAC активной цели,
// сохраняется в NVS (ключ "mac"), ACK «OK BTMAC <mac>».
//
// Б2 (v1.2, закрыт 23.12.2026): MAC активен в коннекте.
// 1) Бут: если в NVS есть MAC — set_auto_reconnect(bda, 10) ДО start():
//    библиотека ESP32-A2DP коннектится по адресу, после исчерпания попыток
//    сама падает в скан по имени (нативный фолбэк).
// 2) BTCONN=<mac> — императивный коннект из морды: сохранение MAC в NVS
//    (идемпотентно с BTMAC), ACK до рестарта, ESP.restart() в SOURCE;
//    на буте коннект идёт к новой цели по MAC. Смена цели = рестарт,
//    публичного disconnect в этой версии библиотеки нет.
//    В SINK BTCONN= даёт ERR BTCONN (SINK не коннектит исходящее).
// 3) CONN=1/0 — статус A2DP-коннекта шлётся в обеих ролях из колбэков
//    onSinkState/onSrcState. S3 рассылает {"conn":1/0} в вебсокет —
//    статус «играет: …» в морде живое событие, не зависшая надпись.
//    Библиотека шлёт по два DISCONNECTED при неудачной попытке —
//    дубликаты {"conn":0} безвредны (дедуп — кандидат на будущее).
// Подмена колбэка GAP сканом безопасна: reconnect идёт по MAC.
//
// СТАТУС: РАБОЧИЙ (этап 9, шаги 1–8 завершены, приёмка шага 8 — 2026-12-19;
// Б2 v1.2 — приёмка 2026-12-23: переключение целей Лайт 2 <-> Mifa_A20
// из морды, бут-коннект по MAC, звук подтверждён на обеих колонках;
// CONN=1/0 до морды подтверждён: статус «играет: …» меняется живым
// событием, разрыв Лайт 2 в бою виден как {"conn":0}).
// Оба плеча подтверждены в бою с S3: SINK (телефон -> S3) и SOURCE
// (S3 -> Mifa/Лайт 2), рестарт-переключение BTOUT 1/0 — 5 циклов без
// крэшей. ГЛАВНЫЙ РЕЗУЛЬТАТ: глобальный объект BluetoothA2DPSource ломал
// SINK-роль (доказано бисекцией); решение — source через new только
// в SOURCE-ветке setup(). Детали и известные ограничения — в README.

// PCB v1/v2: развилка платы введена (options_*_wrover.h, флаги -D PCB_V1/V2,
// сборка только через env *_pcb1/*_pcb2). Железо v1 в пути — прошивка
// не обкатана. В v1 I2S разведён на другие ноги, поэтому пины 26/23 там
// свободны. Свободные пины v1 определены как INPUT (рекомендация
// разработчика: ноги разведены к неиспользуемым интерфейсам, INPUT гасит
// риск наводок от «антенны»).

// ============================================================


#include <Arduino.h>
#include "driver/i2s.h"
#include "BluetoothA2DPSink.h"
#include "BluetoothA2DPSource.h"
#include "options_slave_wrover.h"

#include "esp_bt.h"
#include "esp_bt_main.h"

#include "esp_gap_bt_api.h"
#include "esp_bt_device.h"

#include <Preferences.h>                 // алиса: NVS — имя BT-цели переживает питание

// Распиновка I2S зависит от платы (см. options_slave_wrover.h):
// PCB_V2: BCLK=26<-S3(38), LRC=25<-S3(39), DOUT=23->S3(47), DIN(22)<-S3 DOUT(45)
// PCB_V1: BCLK/LRC/DOUT/DIN — по константам в options (платы разведены иначе)

#define I2S_PORT   I2S_NUM_0     // тракт к S3 — не трогаем
#define SRC_PORT   I2S_NUM_1     // приём от S3 (тест 05)
const uint32_t SAMPLE_RATE = 44100;
const char* SINK_BT_NAME = "yoRadio_Wrover_Sink";
//const char* SRC_BT_NAME  = "Mifa_A20";    // имя колонки, как вещается в эфире

// ---------- режимы ----------
enum WMode : uint8_t { WM_SINK = 0, WM_SOURCE = 1 };

RTC_NOINIT_ATTR uint8_t rtcMode;  // переживает ESP.restart() (NOINIT не перезагружается из флеша);
                                  // после подачи питания содержит мусор — чистится в setup()

static volatile WMode mode = WM_SINK;
static volatile bool srcConnected = false, sinkConnected = false;

// ================= SINK-тракт (тест 04, без изменений) =================
const uint32_t RING_FRAMES = 4096;   // было 8192  8192;   // 32 КБ (~186 мс)
const uint32_t PREFILL    = 2048;
const uint32_t LOW_INSERT = 512;
const uint32_t HIGH_DROP  = 4096;
const uint32_t CHUNK      = 256;

static int16_t ring[RING_FRAMES * 2];
static volatile uint32_t wrPos = 0, rdPos = 0;
static volatile uint32_t stDrops = 0, stIns = 0, stSkip = 0;

BluetoothA2DPSink a2dp_sink;

//алиса: имя BT-цели для A2DP-источника (этап 9, шаг 4). NVS-хранилище
//открывается один раз в setup(), до старта BT-стека.
const char* SRC_BT_DEFAULT = "Mifa_A20"; // фолбэк, если NVS пуст
static char srcName[33] = "Mifa_A20";
static Preferences btPrefs;
//алиса (шаг 1 v1.1): MAC активной BT-цели, NVS ключ "mac". Пока хранится
//и репортится, в коннекте не применяется (коннект по имени библиотеки).
static char srcMac[18] = "";

static inline uint32_t ringAvail() { return wrPos - rdPos; }

void pcm_reader(const uint8_t* data, uint32_t len) {
  uint32_t frames = len / 4;
  const int16_t* p = (const int16_t*)data;
  uint32_t wr = wrPos, rd = rdPos;
  uint32_t space = RING_FRAMES - (wr - rd);
  uint32_t n = (frames < space) ? frames : space;
  for (uint32_t i = 0; i < n; i++) {
    uint32_t idx = (wr++ & (RING_FRAMES - 1)) * 2;
    ring[idx]     = p[2 * i];
    ring[idx + 1] = p[2 * i + 1];
  }
  if (n < frames) stDrops = stDrops + (frames - n);
  wrPos = wr;
}

static int16_t out[CHUNK * 2 + 1];
static int16_t zeros[CHUNK * 2];

void readerTask(void*) {            // всегда живёт: вне SINK кормит тишиной
  bool everStarted = false;
  for (;;) {
    uint32_t avail = ringAvail();
    if (avail == 0) {
      size_t w; i2s_write(I2S_PORT, zeros, sizeof(zeros), &w, portMAX_DELAY);
      continue;
    }
    if (!everStarted) {
      if (avail < PREFILL) {
        size_t w; i2s_write(I2S_PORT, zeros, sizeof(zeros), &w, portMAX_DELAY);
        continue;
      }
      everStarted = true;
    }
    uint32_t take = (avail < CHUNK) ? avail : CHUNK;
    uint32_t rd = rdPos;
    for (uint32_t i = 0; i < take; i++) {
      uint32_t idx = (rd++ & (RING_FRAMES - 1)) * 2;
      out[2 * i]     = ring[idx];
      out[2 * i + 1] = ring[idx + 1];
    }
    rdPos = rd;
    uint32_t outFrames = take;
    if (avail < LOW_INSERT) {                    // голод: вставка повтора
      out[2 * take]     = out[2 * (take - 1)];
      out[2 * take + 1] = out[2 * (take - 1) + 1];
      outFrames = take + 1; stIns = stIns + 1;
    } else if (avail > HIGH_DROP && take > 1) {  // перелив: пропуск кадра
      outFrames = take - 1; stSkip = stSkip + 1;
    }
    size_t w;
    i2s_write(I2S_PORT, out, outFrames * 4, &w, portMAX_DELAY);
  }
}

// ================= SOURCE-тракт (тест 05 + ASRC) =================
const uint32_t SRING_FRAMES = 4096;  // было 8192   8192;   // 32 КБ, ~186 мс
const uint32_t SRING_LOW    = 512;
const uint32_t SRD_BLOCK    = 256;

static int16_t sring[SRING_FRAMES * 2];
static volatile uint32_t s_wr = 0, s_rd = 0;
static volatile uint32_t s_ins = 0, s_skip = 0, s_lost = 0;
static volatile uint32_t s_frames = 0;
static int16_t s_lastL = 0, s_lastR = 0;
static volatile bool srcActive = false;   // приём гейтится режимом

// --- ASRC: приток с частотой станции -> потребление 44,1 кГц ---
static volatile float   s_acc = 0;              // аккумулятор дробного шага
static float            s_step = 48000.0f / 44100.0f;  // стартовая гипотеза ≈ 1.088
static volatile uint32_t s_framesPrev = 0;      // для измерения притока в loop()
static float s_rateSm = 44100.0f;               // сглаженная оценка притока (EMA)
static uint32_t s_msPrev = 0;                   // момент прошлого замера притока
static uint8_t s_rateAnom = 0;                  // подряд идущие аномальные окна притока
static volatile bool s_firstConsume = false;  // первое потребление после коннекта — точка обрезки


//BluetoothA2DPSource a2dp_source;   // убито бисекцией: душило sink
static BluetoothA2DPSource* a2dp_source = nullptr;   // объект создаём только в SOURCE-режиме

static inline uint32_t sfill() { return s_wr - s_rd; }

static void writerTask(void*) {     // всегда живёт: в SINK просто спит
  static int16_t buf[SRD_BLOCK * 2];
  for (;;) {
    if (!srcActive) { vTaskDelay(pdMS_TO_TICKS(100)); continue; }
    size_t rb = 0;
    i2s_read(SRC_PORT, buf, sizeof(buf), &rb, portMAX_DELAY);
    int frames = rb / 4;
    for (int i = 0; i < frames; i++) {
      s_frames = s_frames + 1;
      if (!srcConnected) continue;    // до коннекта: приток меряем, кольцо не копим

      if (sfill() >= SRING_FRAMES - 1) {   // переполнение: сбрасываем самый СТАРЫЙ кадр, новый пишем
        s_rd = s_rd + 1;
        s_skip = s_skip + 1;
        s_firstConsume = true;             // потолок = потребитель простаивал: обрежем при возобновлении

      }
      uint32_t w = s_wr & (SRING_FRAMES - 1);
      sring[w * 2]     = buf[i * 2];
      sring[w * 2 + 1] = buf[i * 2 + 1];
      s_wr = s_wr + 1;
    }
  }
}

int32_t get_data_frames(Frame *frame, int32_t frame_count) {

 if (s_firstConsume) {
    s_firstConsume = false;
    // старт с хвоста: свежие ~46 мс, всё старше — не слушал никто
    s_rd = (s_wr > 2048) ? (s_wr - 2048) : 0;
    s_acc = 0;
  }

  for (int32_t i = 0; i < frame_count; i++) {
    if (sfill() < SRING_LOW + 1) {         // голод: вставка последнего сэмпла
      if (s_wr > 0) s_ins = s_ins + 1;
      else s_lost = s_lost + 1;
      frame[i].channel1 = s_lastL;
      frame[i].channel2 = s_lastR;
      continue;
    }
    s_acc += s_step;                       // дробный шаг чтения
    uint32_t adv = (uint32_t)s_acc;        // целая часть шага
    if (adv > 0) {
      if (sfill() < SRING_LOW + adv) {     // на пропуск не хватает — вставка
        frame[i].channel1 = s_lastL;
        frame[i].channel2 = s_lastR;
        continue;
      }
      s_rd += adv;
      s_acc -= adv;
    }
    uint32_t r0 = s_rd & (SRING_FRAMES - 1);
    uint32_t r1 = (s_rd + 1) & (SRING_FRAMES - 1);
    float f = s_acc;                       // дробь 0..1
    s_lastL = (int16_t)(sring[r0 * 2]     + (sring[r1 * 2]     - sring[r0 * 2])     * f);
    s_lastR = (int16_t)(sring[r0 * 2 + 1] + (sring[r1 * 2 + 1] - sring[r0 * 2 + 1]) * f);
    frame[i].channel1 = s_lastL;
    frame[i].channel2 = s_lastR;
  }
  return frame_count;
}

// ================= колбэки и драйверы I2S =================
static void onSinkState(esp_a2d_connection_state_t st, void*) {
  Serial.printf("[SINK] conn state=%d\n", (int)st);
  if (st == ESP_A2D_CONNECTION_STATE_CONNECTED)    { sinkConnected = true;  Serial1.println("CONN=1"); }
  if (st == ESP_A2D_CONNECTION_STATE_DISCONNECTED) {
    sinkConnected = false;
    rdPos = wrPos;                  // сброс буфера — старое не заиграло
    Serial1.println("CONN=0");
  }
}

// этап 9, шаг 4: AVRCP-метаданные -> UART (протокол v1, новые типы сообщений).
// Шлём только TITLE/ARTIST, пустые и с переводами строк — нормализуем.
static void onAvrcMeta(uint8_t id, const uint8_t *data) {
  if (id != ESP_AVRC_MD_ATTR_TITLE && id != ESP_AVRC_MD_ATTR_ARTIST) return;
  char buf[64];
  strlcpy(buf, (const char*)data, sizeof(buf));
  if (!buf[0]) return;                       // пустые строки телефонов не шлём
  for (char *p = buf; *p; p++) if (*p == '\n' || *p == '\r') *p = ' ';
  const char* tag = (id == ESP_AVRC_MD_ATTR_ARTIST) ? "ARTIST" : "TITLE";
  Serial1.printf("META %s=%s\n", tag, buf);
  Serial.printf("[BT] META %s=%s\n", tag, buf);
}

static void onSrcState(esp_a2d_connection_state_t st, void*) {
  if (st == ESP_A2D_CONNECTION_STATE_CONNECTED) {
    srcConnected = true;
    Serial1.println("CONN=1");      // алиса (Б2): сообщить S3 о коннекте

    //    s_rd = (s_wr > 2048) ? (s_wr - 2048) : 0;   // читаем с запасом ~46 мс, а не с нуля
    s_firstConsume = true;   // при первом запросе кадров обрежем кольцо до хвоста

   s_acc = 0;
    float seed = s_rateSm / 44100.0f;           // факт притока известен до коннекта
    if (seed > 0.90f && seed < 1.20f) s_step = seed;
    // EVT MODE=SRC здесь не нужен: бут уже послал его, дубль был косметикой
    //Serial1.println("EVT MODE=SRC");
  }
  if (st == ESP_A2D_CONNECTION_STATE_DISCONNECTED) {
    srcConnected = false;
    Serial1.println("CONN=0");      // алиса (Б2): разрыв — тоже в морду
    s_rd = s_wr;                    // чтение — в свежие данные
    s_acc = 0; s_lastL = 0; s_lastR = 0;
    s_firstConsume = false;
  }
}

static void installI2S0() {
  i2s_config_t cfg = {};
  cfg.mode                 = (i2s_mode_t)(I2S_MODE_SLAVE | I2S_MODE_TX);
  cfg.sample_rate          = SAMPLE_RATE;
  cfg.bits_per_sample      = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format       = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.intr_alloc_flags     = ESP_INTR_FLAG_LEVEL1;
  
//  cfg.dma_buf_count        = 16;
//  cfg.dma_buf_len          = 128;
  cfg.dma_buf_count        = 32;   // было 16
  cfg.dma_buf_len          = 256;  // было 128

  cfg.use_apll             = false;
  cfg.tx_desc_auto_clear   = true;
  cfg.fixed_mclk           = 0;
  if (i2s_driver_install(I2S_PORT, &cfg, 0, NULL) != ESP_OK) {
    Serial.println("[INIT] I2S0 install FAILED"); while (true) delay(1000);
  }
  i2s_pin_config_t pins = {};
  pins.mck_io_num   = I2S_PIN_NO_CHANGE;
  pins.bck_io_num   = I2S_BCLK;
  pins.ws_io_num    = I2S_LRC;
  pins.data_out_num = I2S_DOUT;
  pins.data_in_num  = I2S_PIN_NO_CHANGE;
  if (i2s_set_pin(I2S_PORT, &pins) != ESP_OK) {
    Serial.println("[INIT] I2S0 set_pin FAILED"); while (true) delay(1000);
  }
}

static void installI2S1() {
  i2s_config_t cfg = {};
  cfg.mode                 = (i2s_mode_t)(I2S_MODE_SLAVE | I2S_MODE_RX);
  cfg.sample_rate          = SAMPLE_RATE;
  cfg.bits_per_sample      = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format       = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.intr_alloc_flags     = ESP_INTR_FLAG_LEVEL1;
  cfg.dma_buf_count        = 16;
  cfg.dma_buf_len          = 128;
  cfg.use_apll             = false;
  cfg.tx_desc_auto_clear   = false;
  cfg.fixed_mclk           = 0;
  if (i2s_driver_install(SRC_PORT, &cfg, 0, NULL) != ESP_OK) {
    Serial.println("[INIT] I2S1 install FAILED"); return;
  }
  i2s_pin_config_t pins = {};
  pins.mck_io_num   = I2S_PIN_NO_CHANGE;
  pins.bck_io_num   = I2S_BCLK;         // 26 <- S3(38)
  pins.ws_io_num    = I2S_LRC;          // 25 <- S3(39)
  pins.data_out_num = I2S_PIN_NO_CHANGE;
  pins.data_in_num  = I2S2_DIN;         // 22 <- S3 DOUT(45)
  if (i2s_set_pin(SRC_PORT, &pins) != ESP_OK) {
    Serial.println("[INIT] I2S1 set_pin FAILED"); return;
  }
}

// ================= переключение режимов (рестартом) =================
static void startSourceMode() {
  // Горячее переключение крешит стек (btc_av_is_connected, LoadProhibited) —
  // переключаемся рестартом: роль переживает ESP.restart() через rtcMode.
  Serial.println("[MODE] SINK -> SOURCE: рестарт в новую роль");
  rtcMode = WM_SOURCE;
  delay(100);                 // дать "OK BTOUT 1" уйти в UART до перезагрузки
  ESP.restart();
}

static void startSinkMode() {
  Serial.println("[MODE] SOURCE -> SINK: рестарт в новую роль");
  rtcMode = WM_SINK;
  delay(100);
  ESP.restart();
}

// ================= шаг 1 (v1.1): BT-скан эфира, SOURCE-only =================
// S3 шлёт BTSCAN=1 -> GAP-дискавери ~10 c (8 слотов по 1.28 c).
// Найденные устройства копим в таблицу (дедуп по MAC, максимум 16),
// строки BTDEV=MAC|имя выгружает uartTask; в конце — BTSCAN DONE n.
// ВАЖНО: esp_bt_gap_register_callback подменяет колбэк ESP32-A2DP.
// Безопасно: первичный поиск по имени давно отработал, reconnect идёт
// по MAC. Но новое подключение ПО ИМЕНИ после первого скана недоступно —
// reconnect спасает. Скан параллельно стримингу — возможны подрывы звука.

#define BTSCAN_MAX 16
struct BtDevRec { uint8_t mac[6]; char name[33]; };
static BtDevRec s_devs[BTSCAN_MAX];
static uint8_t  s_devCnt = 0;              // найдено (пишет BT-задача)
static uint8_t  scanCnt   = 0;             // выгружено в UART (пишет uartTask)
static volatile bool s_scanning = false;
static bool     s_gapCbInstalled = false;
static bool     s_doneSent = false;
static bool     s_scanReq = false;         // скан хоть раз запускался — без этого DONE не шлём

static bool s_macSeen(const uint8_t* m) {
  for (uint8_t i = 0; i < s_devCnt; i++)
    if (!memcmp(s_devs[i].mac, m, 6)) return true;
  return false;
}

static void onDevFound(const uint8_t* mac, const char* nm, uint8_t nmLen) {
  if (!nmLen || s_macSeen(mac) || s_devCnt >= BTSCAN_MAX) return;
  BtDevRec* r = &s_devs[s_devCnt];
  memcpy(r->mac, mac, 6);
  uint8_t n = (nmLen < 32) ? nmLen : 32;
  memset(r->name, 0, sizeof(r->name));
  memcpy(r->name, nm, n);
  r->name[n] = 0;
  for (char* q = r->name; *q; q++)
    if (*q == '|' || (unsigned char)*q < 0x20 || *q == 0x7F) *q = ' ';
  s_devCnt++;
  Serial.printf("[BT] dev found: %02x:%02x:%02x:%02x:%02x:%02x %s\n",
                mac[0], mac[1], mac[2], mac[3], mac[4], mac[5], r->name);
}

// имя из EIR: AD-структуры, тип 0x08 (shortened name) / 0x09 (complete name).
// Без зависимости от esp_bt_gap_get_dev_name_from_eir — парсим сами.
static const char* eirName(const uint8_t* eir, int eirLen, uint8_t* outLen) {
  const uint8_t* p = eir;
  int rem = eirLen;
  while (rem >= 2) {
    int l = p[0], t = p[1];
    if (l < 1 || l + 1 > rem) break;
    if ((t == 0x08 || t == 0x09) && l >= 2) {
      *outLen = (uint8_t)(l - 1);
      return (const char*)(p + 2);
    }
    rem -= l + 1;
    p += l + 1;
  }
  return NULL;
}

static void scanGapCb(esp_bt_gap_cb_event_t ev, esp_bt_gap_cb_param_t* p) {
  if (ev == ESP_BT_GAP_DISC_RES_EVT) {
    for (int i = 0; i < p->disc_res.num_prop; i++) {
      const esp_bt_gap_dev_prop_t* pr = &p->disc_res.prop[i];
      if (pr->type == ESP_BT_GAP_DEV_PROP_BDNAME && pr->len > 0 && pr->val) {
        onDevFound(p->disc_res.bda, (const char*)pr->val, (uint8_t)pr->len);
      } else if (pr->type == ESP_BT_GAP_DEV_PROP_EIR && pr->val) {
        uint8_t nl = 0;
        const char* nm = eirName((const uint8_t*)pr->val, pr->len, &nl);
        if (nm && nl) onDevFound(p->disc_res.bda, nm, nl);
      }
    }
  } else if (ev == ESP_BT_GAP_DISC_STATE_CHANGED_EVT) {
    if (p->disc_st_chg.state == ESP_BT_GAP_DISCOVERY_STOPPED) {
      s_scanning = false;                   // uartTask дошлёт хвост и пошлёт DONE
      Serial.printf("[BT] discovery stopped, found=%u\n", s_devCnt);
    }
  }
}
/*
static void flushScan() {
  while (scanCnt < s_devCnt) {
    const BtDevRec* r = &s_devs[scanCnt];
    char mac[18];
    snprintf(mac, sizeof(mac), "%02x:%02x:%02x:%02x:%02x:%02x",
             r->mac[0], r->mac[1], r->mac[2], r->mac[3], r->mac[4], r->mac[5]);
    Serial1.printf("BTDEV=%s|%s\n", mac, r->name);
    Serial.printf("[BT] -> %s|%s\n", mac, r->name);
    scanCnt = scanCnt + 1;
  }
  if (!s_scanning && s_devCnt > 0 && scanCnt == s_devCnt && !s_doneSent) {
    Serial1.printf("BTSCAN DONE %u\n", s_devCnt);
    Serial.printf("[BT] BTSCAN DONE %u\n", s_devCnt);
    s_doneSent = true;
  }
}
*/
static void flushScan() {
  while (scanCnt < s_devCnt) {
    const BtDevRec* r = &s_devs[scanCnt];
    char mac[18];
    snprintf(mac, sizeof(mac), "%02x:%02x:%02x:%02x:%02x:%02x",
             r->mac[0], r->mac[1], r->mac[2], r->mac[3], r->mac[4], r->mac[5]);
    Serial1.printf("BTDEV=%s|%s\n", mac, r->name);
    Serial.printf("[BT] -> %s|%s\n", mac, r->name);
    scanCnt = scanCnt + 1;
  }
  //алиса: DONE уходит после любого завершённого скана, включая пустой (found=0).
  //Гейт s_scanReq не даёт слать DONE 0 спонтанно до первого BTSCAN=1.
  if (s_scanReq && !s_scanning && scanCnt == s_devCnt && !s_doneSent) {
    Serial1.printf("BTSCAN DONE %u\n", s_devCnt);
    Serial.printf("[BT] BTSCAN DONE %u\n", s_devCnt);
    s_doneSent = true;
  }
}



// ================= UART: протокол v1 =================
static void handleCmd(const char* line) {
  if (!strcmp(line, "PING")) { Serial1.println("PONG"); return; }
  if (!strcmp(line, "BTOUT 1")) {
    if (mode == WM_SOURCE) { Serial1.println("OK BTOUT 1"); return; }
    Serial1.println("OK BTOUT 1");
    startSourceMode();
    return;
  }
  if (!strcmp(line, "BTOUT 0")) {
    if (mode == WM_SINK) { Serial1.println("OK BTOUT 0"); return; }
    Serial1.println("OK BTOUT 0");
    startSinkMode();
    return;
  }
  if (!strcmp(line, "STAT")) {
    Serial1.printf("STAT MODE=%s CONN=%d\n",
                   (mode == WM_SOURCE) ? "SRC" : "SINK",
                   ((mode == WM_SOURCE) ? srcConnected : sinkConnected) ? 1 : 0);
    return;
  }

  //алиса: имя BT-цели от S3. Сохраняем в NVS, ACK нужен ретраю на стороне S3.
  //Работает в обеих ролях: сохранить можно во время игры радио в BT_OUT,
  //применится при следующем старте a2dp_source (имя должно стоять до старта стека).
  if (!strncmp(line, "BTNAME=", 7)) {
    char nm[33];
    strlcpy(nm, line + 7, sizeof(nm));    // жёсткий потолок 32 символа
    for (char* p = nm; *p; p++)           // подстраховка: непечатные -> пробел
      if ((unsigned char)*p < 0x20 || *p == 0x7F) *p = ' ';
    if (strcmp(nm, srcName)) {            // пишем только при изменении — бережём флеш
      strlcpy(srcName, nm, sizeof(srcName));
      btPrefs.putString("name", srcName);
      Serial.printf("[BT] srcName updated: %s\n", srcName);
    }
    Serial1.printf("OK BTNAME %s\n", srcName);
    return;
  }

  //алиса (шаг 1 v1.1): MAC активной BT-цели от S3. Формат строго
  //xx:xx:xx:xx:xx:xx (17 символов, разделитель ':'). В любой роли:
  //сохранить можно всегда, применится при следующем старте SOURCE.
  if (!strncmp(line, "BTMAC=", 6)) {
    const char* m = line + 6;
    bool ok = (strlen(m) == 17);
    if (ok) {
      for (int i = 0; ok && i < 17; i++) {
        char c = m[i];
        if (i % 3 == 2) ok = (c == ':');
        else ok = ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'));
      }
    }
    if (!ok) { Serial1.println("ERR BTMAC"); return; }
    if (strcmp(m, srcMac)) {              // пишем только при изменении — бережём флеш
      strlcpy(srcMac, m, sizeof(srcMac));
      btPrefs.putString("mac", srcMac);
      Serial.printf("[BT] srcMac updated: %s\n", srcMac);
    }
    Serial1.printf("OK BTMAC %s\n", srcMac);
    return;
  }

    //алиса (Б2, v1.2): принудительный коннект по MAC. Публичного disconnect
  //в этой версии библиотеки нет, поэтому переключение цели — рестартом,
  //как уже делает смена роли BTOUT: MAC к этому моменту в NVS, на буте
  //set_auto_reconnect(bda) скомандует коннект по адресу. Стек поднимается
  //чистым, без борьбы с внутренней логикой реконнекта.
  if (!strncmp(line, "BTCONN=", 7)) {
    const char* m = line + 7;
    bool ok = (strlen(m) == 17);
    if (ok) {
      for (int i = 0; ok && i < 17; i++) {
        char c = m[i];
        if (i % 3 == 2) ok = (c == ':');
        else ok = ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'));
      }
    }
    if (!ok || mode != WM_SOURCE) { Serial1.println("ERR BTCONN"); return; }
    if (strcmp(m, srcMac)) {              // пишем только при изменении — бережём флеш
      strlcpy(srcMac, m, sizeof(srcMac));
      btPrefs.putString("mac", srcMac);
    }
    Serial1.printf("OK BTCONN %s\n", srcMac);   // ACK до рестарта — чтобы успел уйти
    Serial.printf("[BT] BTCONN=%s -> рестарт в SOURCE\n", srcMac);
    rtcMode = WM_SOURCE;
    delay(100);
    ESP.restart();
    return;
  }

  //алиса (шаг 1 v1.1): старт GAP-скана. Только SOURCE и только один за раз;
  //в SINK роль-приёмник эфир не сканирует — ERR.
  if (!strcmp(line, "BTSCAN=1")) {
    if (mode != WM_SOURCE || s_scanning) { Serial1.println("ERR BTSCAN"); return; }
    if (!s_gapCbInstalled) {
      esp_err_t rg = esp_bt_gap_register_callback(scanGapCb);
      Serial.printf("[BT] gap cb register=%d\n", (int)rg);
      if (rg != ESP_OK) { Serial1.println("ERR BTSCAN"); return; }
      s_gapCbInstalled = true;
    }
    s_devCnt = 0; scanCnt = 0; s_doneSent = false;
    esp_err_t d = esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY, 8, 0); // 8*1.28с ~ 10с
    if (d == ESP_OK) {
      s_scanning = true;
      s_scanReq = true;                     // теперь DONE в конце обязан уйти, даже с нулём
      Serial.println("[BT] discovery started (~10s)");
      Serial1.println("OK BTSCAN");
    } else {
      Serial.printf("[BT] discovery start err=%d\n", (int)d);
      Serial1.println("ERR BTSCAN");
    }
    return;
  }

  Serial1.printf("ERR UNKNOWN\n");
}

static void uartTask(void*) {
  static char line[64];
  size_t n = 0;
  for (;;) {
    while (Serial1.available()) {
      char c = (char)Serial1.read();
      if (c == '\n' || c == '\r') {
        if (n) {
          line[n] = 0;
          Serial.printf("[UART] <- %s\n", line);   // эхо команды в монитор COM4
          handleCmd(line);
          n = 0;
        }
        continue;
      }
      if (n < sizeof(line) - 1) line[n++] = c;
    }
    //алиса (шаг 1 v1.1): выгрузка результатов скана — из задачи UART,
    //чтобы BT-колбэк не смешивался с UART-выводом. Только в SOURCE.
    if (mode == WM_SOURCE) flushScan();
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// ================= setup / loop =================
void setup() {
  if (esp_reset_reason() == ESP_RST_POWERON) rtcMode = WM_SINK;  // питание появилось — стартуем в SINK

   // rtcMode = WM_SOURCE;   // ВРЕМЕННО: тест SOURCE в изоляции, убрать после проверки


  Serial.begin(115200);

  #if defined(PCB_V1)
  // PCB v1: свободные пины — подстраховка (рекомендация разработчика).
  // Ноги разведены дорожками к интерфейсам (дисплей, I2S и т.д.), но в
  // конфигурации v1 не используются. Вход без подтяжек — нейтральный
  // вариант: не конфликтует с возможными внешними цепями на дорожках.
  // Ставим ДО installI2S0/1: i2s_set_pin перенастроит всё, что ему нужно.
  // В v1 I2S на других ногах — поэтому 26/23 здесь свободны (в v2 их бы
  // не трогали: BCLK/DOUT основного тракта).
    const uint8_t free_pins[] = {36, 39, 34, 32, 26, 27, 13, 23, 5};
    for (auto p : free_pins) pinMode(p, INPUT);
  #endif
  
  //работает только при CONFIG_LOG_MAXIMUM_LEVEL=4 в файле 
  //C:\Users\zaytsev\.platformio\packages\framework-arduinoespressif32-esp32-libs\qio_qspi\include\sdkconfig.h 817 строка   
  //esp_log_level_set("*", ESP_LOG_DEBUG);

  delay(300);
  Serial1.begin(115200, SERIAL_8N1, UART_FROM_MASTER_RX, UART_TO_MASTER_TX);
  
  btPrefs.begin("btsrc", false);                       // namespace btsrc, R/W
  btPrefs.getString("name", srcName, sizeof(srcName)); // ключа нет — останется дефолт
  Serial.printf("[BT] srcName=%s\n", srcName);
  btPrefs.getString("mac", srcMac, sizeof(srcMac));    // ключа нет — останется пустым
//  if (srcMac[0]) Serial.printf("[BT] srcMac=%s (пока не применяется в коннекте)\n", srcMac);
  if (srcMac[0]) Serial.printf("[BT] srcMac=%s (бут-коннект по MAC активен)\n", srcMac);


  installI2S0();
  installI2S1();   // ставим один раз на всё время жизни — задачи гейтятся флагами

//  xTaskCreatePinnedToCore(readerTask, "rdr",  6144, NULL, 5, NULL, 1); // в S3 — всегда
//  xTaskCreatePinnedToCore(writerTask, "i2sw", 4096, NULL, 5, NULL, 0); // от S3 — гейт
//  xTaskCreatePinnedToCore(uartTask,   "uart", 3072, NULL, 4, NULL, 0);

xTaskCreatePinnedToCore(readerTask, "rdr",  6144, NULL, 5,  NULL, 1); // в S3 — всегда
  xTaskCreatePinnedToCore(writerTask, "i2sw", 4096, NULL, 10, NULL, 1); // от S3 — гейт (был core 0, prio 5)
  xTaskCreatePinnedToCore(uartTask,   "uart", 3072, NULL, 4,  NULL, 0);



  //#if 0 // === БИСЕКЦИЯ A: SOURCE выключен (объект закомментирован выше) ===
  if (rtcMode == WM_SOURCE) {
    // рестарт-переключение: бут сразу в SOURCE, без промежуточного sink
    srcActive = true;
    srcConnected = false;

    a2dp_source = new BluetoothA2DPSource();      // живёт только в этой роли

    a2dp_source->set_on_connection_state_changed(onSrcState);
    a2dp_source->set_auto_reconnect(true);

    //алиса (Б2): MAC из NVS — приоритет. Копируем его в last_connection,
    //библиотека коннектится по адресу; после исчерпания попыток сама
    //падает в скан по имени — фолбэк у неё нативный.
    if (srcMac[0]) {
      uint8_t bda[6];
      if (sscanf(srcMac, "%hhx:%hhx:%hhx:%hhx:%hhx:%hhx",
                 &bda[0], &bda[1], &bda[2], &bda[3], &bda[4], &bda[5]) == 6) {
        a2dp_source->set_auto_reconnect(bda, 10);
        Serial.printf("[BT] boot connect by MAC %s\n", srcMac);
      }
    }

//    a2dp_source->start(SRC_BT_NAME, get_data_frames);
    a2dp_source->start(srcName, get_data_frames);

    mode = WM_SOURCE;
    Serial.println("[MODE] boot in SOURCE (RTC)");
    Serial1.println("EVT MODE=SRC");
  } else 
  //#endif
  {
    a2dp_sink.set_stream_reader(pcm_reader, false);
    a2dp_sink.set_on_connection_state_changed(onSinkState);
    a2dp_sink.set_auto_reconnect(true, 20);

    a2dp_sink.set_avrc_metadata_attribute_mask(ESP_AVRC_MD_ATTR_TITLE | ESP_AVRC_MD_ATTR_ARTIST);
    a2dp_sink.set_avrc_metadata_callback(onAvrcMeta);

    Serial.printf("[MEM] до BT: heap=%u internal=%u\n",
                  ESP.getFreeHeap(),
                  heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));


    a2dp_sink.clean_last_connection();   // забыть старую пару: телефон её уже удалил,
                                         // дозваниваться по мёртвому адресу больше нечего

    a2dp_sink.start(SINK_BT_NAME);


     //esp_err_t nm = esp_bt_dev_set_device_name(SINK_BT_NAME);
     esp_err_t nm = esp_bt_gap_set_device_name(SINK_BT_NAME);

    Serial.printf("[BT] set_name=%d (%s)\n", (int)nm, SINK_BT_NAME);
    
// решающий тест: вручную объявляем себя в эфире
    esp_err_t sm = esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE, ESP_BT_GENERAL_DISCOVERABLE);
    const uint8_t* a = esp_bt_dev_get_address();
    if (a) {
      Serial.printf("[BT] scan_mode=%d addr=%02x:%02x:%02x:%02x:%02x:%02x\n",
                    (int)sm, ESP_BD_ADDR_HEX(a));
    } else {
      Serial.printf("[BT] scan_mode=%d addr=NULL (адрес ещё не назначен — это нормально сразу после start)\n", (int)sm);
    }



    Serial.printf("[MEM] после BT: heap=%u internal=%u ctrl=%d bluedroid=%d\n",
                  ESP.getFreeHeap(),
                  heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                  (int)esp_bt_controller_get_status(),
                  (int)esp_bluedroid_get_status());

    mode = WM_SINK;
    Serial.println("[MODE] boot in SINK");
    Serial1.println("EVT MODE=SINK");   // S3 синхронизирует флаг btout
  }
}

void loop() {
  static uint32_t last = 0;
  if (millis() - last > 2000) {
    last = millis();
    if (mode == WM_SOURCE) {
      // измерение притока по фактическим интервалам между окнами
      uint32_t fNow = s_frames;
      uint32_t msNow = millis();
      uint32_t dF = fNow - s_framesPrev;
      uint32_t dMs = msNow - s_msPrev;
      float rate = 0;
      if (s_msPrev && dMs) rate = dF * 1000.0f / dMs;
      s_framesPrev = fNow;
      s_msPrev = msNow;

      // оценка притока: детектор смены станции + EMA
      if (rate > 20000.0f && rate < 65000.0f) {
        if (fabsf(rate - s_rateSm) > 0.02f * s_rateSm) {
          s_rateAnom++;
          if (s_rateAnom >= 2) {                     // два окна подряд — смена станции
            s_rateSm = rate;
            s_rateAnom = 0;
            if (srcConnected) {                      // мгновенный пересев шага
              float r2 = rate / 44100.0f;
              if (r2 > 0.90f && r2 < 1.20f) { s_step = r2; s_acc = 0; }
            }
          }
        } else {
          s_rateAnom = 0;
          float a = srcConnected ? 0.2f : 0.6f;      // до коннекта EMA сходится быстро
          s_rateSm = (1.0f - a) * s_rateSm + a * rate;
        }
      }

      // регулятор уровня кольца к цели 2048; у краёв — ускоренно
      if (srcConnected) {
        uint32_t f = sfill();
        float denom = (f > 6144) ? 10.0f : 30.0f;
        float ratio  = s_rateSm / 44100.0f;
        float corr   = ((int32_t)f - 2048) / (44100.0f * denom);
        float target = ratio + corr;
        float k = (f < 1024 || f > 6144) ? 0.5f : 0.1f;
        if (target > 0.90f && target < 1.20f) s_step = (1.0f - k) * s_step + k * target;
      }

      Serial.printf("[SRC] fill=%u, ins=%u skip=%u lost=%u, conn=%d, inRate=%.0f, step=%.3f\n",
                    (unsigned)sfill(), (unsigned)s_ins, (unsigned)s_skip,
                    (unsigned)s_lost, srcConnected ? 1 : 0, rate, s_step);
    } else {
      Serial.printf("[RING] fill=%u кадров, ins=%u skip=%u drop=%u\n",
                    (unsigned)ringAvail(), (unsigned)stIns,
                    (unsigned)stSkip, (unsigned)stDrops);
    }
  }
}
