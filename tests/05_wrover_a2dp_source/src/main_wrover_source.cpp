/* ============================================================
   main_wrover_source.cpp — тест 05, сторона Wrover:
   I2S-слейв-RX (блок 2) + BluetoothA2DPSource (начало этапа 9)

   Что делает тест (общая картина):
     S3 (мастер шины) шлёт тестовый тон 1000 Гц в DOUT(GPIO45),
     который уже ветвится на ЦАП и на Wrover DIN (GPIO22) — джампер
     «радио → BT». Wrover читает поток вторым блоком I2S
     (I2S_NUM_1, SLAVE | RX — раскладка из options_slave_wrover.h)
     и подаёт его в BT-колонку как A2DP-источник
     (BluetoothA2DPSource, libs/ESP32-A2DP 1.8.12).

   Критерий теста: BT-колонка играет тот же тон 1000 Гц;
   отключение джампера DOUT(45)→DIN(22) убивает звук в колонке,
   но не в наушниках на S3.

   Архитектура — зеркальна этапу 8 (btsource основной прошивки):
     писатель (core 0): i2s_read -> кольцевой буфер 32 КБ;
        кольцо полное -> пропуск кадра (skip);
     потребитель (BT-колбэк get_data_frames): кольцо -> кадры;
        fill < LOW -> повтор последнего кадра (ins, без расхода);
        кольцо пусто -> тишина (lost);
     loop(): сводка счётчиков раз в 2 с.

   Примечание: до подключения колонки BT-колбэк не зовётся, кольцо
   заполняется до отказа (skip растёт — это норма). После
   подключения fill оседает на рабочем уровне, счётчики стихают.

   Роли тактов НЕ меняются: S3 — мастер (BCLK/LRC), Wrover — слейв
   обоих блоков (TX блока 0 не участвует в тесте).
   ============================================================ */
#include <Arduino.h>
#include <driver/i2s.h>
#include "BluetoothA2DPSource.h"
#include "options_slave_wrover.h"

// Собственный экземпляр источника (в библиотеке глобального нет,
// официальные примеры создают объект сами)
static BluetoothA2DPSource a2dp_source;

// Имя BT-колонки (sink). ЗАМЕНИ на имя твоего устройства!
static const char* BT_SINK_NAME = "Mifa_A20";

#define RING_FRAMES 8192              // 32 КБ, ~186 мс при 44100
#define RING_BYTES  (RING_FRAMES * 4)
#define RING_LOW    512               // порог вставок (~12 мс)
#define RD_BLOCK    256               // кадров за i2s_read

static int16_t s_ring[RING_BYTES / 2];
static volatile uint32_t s_wr = 0, s_rd = 0;
static volatile uint32_t s_ins = 0, s_skip = 0, s_lost = 0;
static volatile uint32_t s_frames = 0, s_nonZero = 0;
static int16_t s_lastL = 0, s_lastR = 0;

static inline uint32_t fill() { return s_wr - s_rd; }

static void writerTask(void *) {
  static int16_t buf[RD_BLOCK * 2];
  for (;;) {
    size_t rb = 0;
    i2s_read(I2S_NUM_1, buf, sizeof(buf), &rb, portMAX_DELAY);
    int frames = rb / 4;
    for (int i = 0; i < frames; i++) {
      uint32_t f = s_frames + 1;       // инкремент через локальную
      s_frames = f;                    // копию — volatile++ deprecated
      if (buf[i * 2] | buf[i * 2 + 1]) s_nonZero = s_nonZero + 1;
      if (fill() >= RING_FRAMES - 1) { s_skip = s_skip + 1; continue; }
      uint32_t w = s_wr & (RING_FRAMES - 1);
      s_ring[w * 2] = buf[i * 2];
      s_ring[w * 2 + 1] = buf[i * 2 + 1];
      s_wr = s_wr + 1;
    }
  }
}

int32_t get_data_frames(Frame *frame, int32_t frame_count) {
  for (int32_t i = 0; i < frame_count; i++) {
    if (fill() < RING_LOW) {
      if (s_wr > 0) s_ins = s_ins + 1;
      else s_lost = s_lost + 1;
      frame[i].channel1 = s_lastL;
      frame[i].channel2 = s_lastR;
      continue;
    }
    uint32_t r = s_rd & (RING_FRAMES - 1);
    s_lastL = s_ring[r * 2];
    s_lastR = s_ring[r * 2 + 1];
    frame[i].channel1 = s_lastL;
    frame[i].channel2 = s_lastR;
    s_rd = s_rd + 1;
  }
  return frame_count;
}

static void onConnState(esp_a2d_connection_state_t state, void *) {
  // 0=disconnected 1=connecting 2=connected 3=disconnecting
  Serial.printf("[BT] connection state: %d\n", state);
}

static void stats() {
  static uint32_t t0 = 0;
  static uint32_t f0 = 0, nz0 = 0, ins0 = 0, sk0 = 0, ls0 = 0;
  uint32_t now = millis();
  if (now - t0 < 2000) return;
  t0 = now;
  uint32_t df = s_frames - f0;
  Serial.printf("[I2S] %lu B/2s (расч. 354304), nz %.1f%% | [RING] fill %lu | ins %lu skip %lu lost %lu\n",
                (unsigned long)(df * 4),
                100.0f * (s_nonZero - nz0) / max(1UL, df),
                (unsigned long)fill(),
                (unsigned long)(s_ins - ins0),
                (unsigned long)(s_skip - sk0),
                (unsigned long)(s_lost - ls0));
  f0 = s_frames; nz0 = s_nonZero; ins0 = s_ins; sk0 = s_skip; ls0 = s_lost;
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("[SRC] test 05: Wrover I2S_NUM_1 slave-RX -> A2DP source");

  i2s_config_t cfg = {
    .mode = (i2s_mode_t)(I2S_MODE_SLAVE | I2S_MODE_RX),
    .sample_rate = 44100,
    .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
    .channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT,
    .communication_format = I2S_COMM_FORMAT_STAND_I2S,
    .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
    .dma_buf_count = 16,
    .dma_buf_len = 128,
    .use_apll = false,
    .tx_desc_auto_clear = false,
    .fixed_mclk = 0,
  };
  i2s_pin_config_t pins = {
    .mck_io_num = I2S_PIN_NO_CHANGE,
    .bck_io_num = I2S_BCLK,          // 26 <- S3(38)
    .ws_io_num = I2S_LRC,            // 25 <- S3(39)
    .data_out_num = I2S_PIN_NO_CHANGE,
    .data_in_num = I2S2_DIN,         // 22 <- S3 DOUT(45)
  };
  esp_err_t err = i2s_driver_install(I2S_NUM_1, &cfg, 0, nullptr);
  Serial.printf("[INIT] install: %d\n", err);
  err = i2s_set_pin(I2S_NUM_1, &pins);
  Serial.printf("[INIT] set_pin: %d\n", err);

  xTaskCreatePinnedToCore(writerTask, "i2s_wr", 4096, nullptr, 5, nullptr, 0);

  a2dp_source.set_on_connection_state_changed(onConnState);
  a2dp_source.set_auto_reconnect(true);   // по умолчанию и так on — явность для читателя
  a2dp_source.start(BT_SINK_NAME, get_data_frames);
  Serial.printf("[SRC] A2DP source started, ищем '%s'...\n", BT_SINK_NAME);
}

void loop() {
  vTaskDelay(pdMS_TO_TICKS(1000));
  stats();
}
