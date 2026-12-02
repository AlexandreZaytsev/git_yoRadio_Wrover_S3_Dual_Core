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

static void rxTask(void*) {
  static char line[64];
  size_t n = 0;
  for (;;) {
    while (Serial1.available()) {
      char c = (char)Serial1.read();
      if (c == '\n' || c == '\r') {
        if (n) {
          line[n] = 0;
          Serial.printf("[WROVER] %s\n", line);
          // синхронизация флага: EVT — самосообщение Wrover, STAT — ответ на наш запрос
          if (!strncmp(line, "EVT MODE=SRC",   12)) { s_btout = true;  s_statSeen = true; }
          if (!strncmp(line, "EVT MODE=SINK",  13)) { s_btout = false; s_statSeen = true; }
          if (!strncmp(line, "STAT MODE=SRC",  13)) { s_btout = true;  s_statSeen = true; }
          if (!strncmp(line, "STAT MODE=SINK", 14)) { s_btout = false; s_statSeen = true; }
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

} // namespace wrlink
