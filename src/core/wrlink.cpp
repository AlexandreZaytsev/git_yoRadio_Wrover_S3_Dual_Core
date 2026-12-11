/* ============================================================
   wrlink.cpp — реализация канала (см. описание в wrlink.h).
   Отдельная FreeRTOS-задача rxTask (core 0): чтение строк до \n,
   парсинг EVT/STAT -> s_btout + s_statSeen, опрос STAT до первого
   сообщения. Отправка — sendBtout(); флаг ставится оптимистично,
   фактическая роль подтверждается EVT'ом Wrover.
   ============================================================ */

#include "wrlink.h"
#include "options.h"

namespace wrlink {

static volatile bool s_btout = false;
static volatile bool s_statSeen = false;   // Wrover хоть раз сообщил свой режим (STAT или EVT)
static uint32_t s_lastPoll = 0;            // момент последнего STAT-запроса при буте

/* этап 9, шаг 4: метаданные BT (TITLE/ARTIST) и уведомление о смене BT_OUT */
static char s_artist[40], s_title[48];
static volatile bool s_meta = false, s_btoutChanged = false;


static void rxTask(void*) {
  static char line[96];  //[64]
  size_t n = 0;
  for (;;) {
    while (Serial1.available()) {
      char c = (char)Serial1.read();
      if (c == '\n' || c == '\r') {
        if (n) {
          line[n] = 0;
          Serial.printf("[WROVER] %s\n", line);
          // синхронизация флага: EVT — самосообщение Wrover, STAT — ответ на наш запрос
          // этап 9, шаг 4: фиксируем смену BT_OUT для индикатора потребителя
          bool prevBtout = s_btout;
          if (!strncmp(line, "EVT MODE=SRC",   12)) { s_btout = true;  s_statSeen = true; }
          if (!strncmp(line, "EVT MODE=SINK",  13)) { s_btout = false; s_statSeen = true; }
          if (!strncmp(line, "STAT MODE=SRC",  13)) { s_btout = true;  s_statSeen = true; }
          if (!strncmp(line, "STAT MODE=SINK", 14)) { s_btout = false; s_statSeen = true; }
          if (prevBtout != s_btout) s_btoutChanged = true;

          // этап 9, шаг 4: метаданные трека от Wrover (SINK-роль, AVRCP).
          // Телефон шлёт их по несколько раз на трек — дублируемый текст
          // перезаписываем без взведения флага: перерисовки не будет.
          if (!strncmp(line, "META TITLE=",  11)) {
            const char* t = line + 11;
            if (strcmp(t, s_title)) { strlcpy(s_title, t, sizeof(s_title)); s_meta = true; }
          }
          if (!strncmp(line, "META ARTIST=", 12)) {
            const char* a = line + 12;
            if (strcmp(a, s_artist)) { strlcpy(s_artist, a, sizeof(s_artist)); s_meta = true; }
          }

          n = 0;
        }
        continue;
      }
      if (n < sizeof(line) - 1) line[n++] = c;
    }
    // бут S3: пока Wrover не сообщил свой режим — опрашиваем раз в 2 с.
    // Если Wrover обесточен, опрос просто продолжается: включится — ответит.
    if (!s_statSeen && millis() - s_lastPoll > 2000) {
      s_lastPoll = millis();
      Serial1.println("STAT");
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

void init() {
  // ВАЖНО: у Serial1.begin порядок (baud, config, RX, TX) — приёмник первым!
  Serial1.begin(115200, SERIAL_8N1, UART_FROM_SLAVE_RX, UART_TO_SLAVE_TX);
  Serial.printf("[WRLINK] UART1 init (RX=%d TX=%d), PING...\n",
                UART_FROM_SLAVE_RX, UART_TO_SLAVE_TX);
  xTaskCreatePinnedToCore(rxTask, "wrlink", 3072, nullptr, 4, nullptr, 0);
  ping();
}

void ping()          { Serial1.println("PING"); }

void sendBtout(bool on) {
  s_btout = on;      // оптимистично; фактическое состояние подтвердится EVT'ом
  Serial.printf("[WRLINK] -> BTOUT %d\n", on ? 1 : 0);
  Serial1.printf("BTOUT %d\n", on ? 1 : 0);
}
bool btoutOn()       { return s_btout; }
bool statSeen()      { return s_statSeen; }

    /* этап 9, шаг 4: доступ к метаданным и уведомлению о смене BT_OUT */
    bool btoutChanged() { bool v = s_btoutChanged; s_btoutChanged = false; return v; }
    bool metaPending()  { return s_meta; }
    const char* metaArtist() { return s_artist; }
    const char* metaTitle()  { return s_title; }
    void metaTaken() { s_meta = false; s_artist[0] = 0; s_title[0] = 0; }

} // namespace wrlink
