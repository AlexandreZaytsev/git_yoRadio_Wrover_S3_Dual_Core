/* ============================================================
   main_s3_tone.cpp — тест 05, сторона S3: мастер шины, тон 1000 Гц

   Что делает тест (общая картина):
     S3 — мастер дуплексного I2S (тот же режим, что в основной
     прошивке: MASTER | TX | RX). TX (DOUT GPIO45) выдаёт тестовый
     тон 1000 Гц; линия уже ветвится на ЦАП PCM5102 (локальный
     контроль) и параллельно на Wrover DIN (GPIO22) — джампер
     «радио → BT» врезан ранее, новых проводов не требуется.
     RX (DIN GPIO47) в этом тесте свободен: линия Wrover-DOUT(23)
     не используется, шум плавающего входа — норма (этап 3).

   Критерий теста: BT-колонка играет тот же тон 1000 Гц;
   выдёргивание джампера DOUT(45)→DIN(22) убивает звук в колонке,
   но не в наушниках на S3 — значит звучит именно поток S3.

   Пины — из config/options_master_s3.h, править здесь не нужно.
   ============================================================ */
#include <Arduino.h>
#include <math.h>
#include <driver/i2s.h>
#include "options_master_s3.h"

#define SR        44100
#define TONE_HZ   1000
#define TONE_AMP  9000     // ~27% шкалы, как на этапе 4
#define FRAMES    2048   // было 512 — меньше итераций, ровнее поток

static int16_t txBuf[FRAMES * 2];
static int16_t rxBuf[FRAMES * 2];
static uint32_t txBytes = 0, rxBytes = 0, rxNonZero = 0;
static uint32_t tLast = 0;

static void fillSine() {
  static float phase = 0.0f;
  const float dph = 2.0f * PI * TONE_HZ / SR;   // приращение фазы на кадр
  for (int i = 0; i < FRAMES; i++) {
    int16_t v = (int16_t)(TONE_AMP * sinf(phase));
    txBuf[i * 2]     = v;
    txBuf[i * 2 + 1] = v;
    phase += dph;
    if (phase >= 2.0f * PI) phase -= 2.0f * PI;  // без накопления ошибки double
  }
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("[MASTER] test 05: S3 tone master (TX=1000Hz)");

  i2s_config_t cfg = {
    .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX | I2S_MODE_RX),
    .sample_rate = SR,
    .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
    .channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT,
    .communication_format = I2S_COMM_FORMAT_STAND_I2S,
    .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
    .dma_buf_count = 16,
    .dma_buf_len = 128,
    .use_apll = false,
    .tx_desc_auto_clear = true,
    .fixed_mclk = 0,
  };
  i2s_pin_config_t pins = {
    .mck_io_num = I2S_PIN_NO_CHANGE,
    .bck_io_num = I2S_BCLK,          // 38
    .ws_io_num = I2S_LRC,            // 39
    .data_out_num = I2S_DOUT,        // 45 -> ЦАП + Wrover(22)
    .data_in_num = I2S_DIN,          // 47 <- Wrover(23), в тесте свободна
  };
  esp_err_t err = i2s_driver_install(I2S_NUM_0, &cfg, 0, nullptr);
  Serial.printf("[INIT] install: %d\n", err);
  err = i2s_set_pin(I2S_NUM_0, &pins);
  Serial.printf("[INIT] set_pin: %d\n", err);
}

void loop() {
  fillSine();
  size_t w = 0;
  i2s_write(I2S_NUM_0, txBuf, sizeof(txBuf), &w, portMAX_DELAY);
  txBytes += w;

  size_t r = 0;
  if (i2s_read(I2S_NUM_0, rxBuf, sizeof(rxBuf), &r, 0) == ESP_OK) {
    rxBytes += r;
    for (size_t i = 0; i < r / 2; i++)
      if (rxBuf[i]) rxNonZero++;
  }

  uint32_t now = millis();
  if (now - tLast >= 2000) {
    tLast = now;
    Serial.printf("[TX] %lu B/2s (расч. 352800) | [RX] %lu B/2s, nz %lu\n",
                  (unsigned long)txBytes, (unsigned long)rxBytes,
                  (unsigned long)rxNonZero);
    txBytes = 0; rxBytes = 0; rxNonZero = 0;
  }
}
