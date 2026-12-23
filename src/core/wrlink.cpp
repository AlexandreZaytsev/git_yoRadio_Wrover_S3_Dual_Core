/* ============================================================
   wrlink.cpp — реализация канала (см. описание в wrlink.h).
   Отдельная FreeRTOS-задача rxTask (core 0): чтение строк до \n,
   парсинг EVT/STAT -> s_btout + s_statSeen, опрос STAT до первого
   сообщения. Отправка — sendBtout(); флаг ставится оптимистично,
   фактическая роль подтверждается EVT'ом Wrover.

   Этап 9, шаг 4: sendBtname() — имя BT-цели, шлётся сразу,
   ретрай раз в 2 с до ACK «OK BTNAME» (вентиль s_statSeen);
   META TITLE/ARTIST — метаданные трека от SINK-роли.

   Этап 9, шаги 1–2 (протокол v1.1): BT-скан — sendBtscan() шлёт
   BTSCAN=1; приём BTDEV=MAC|имя копится в таблицу (дедуп по MAC);
   BTSCAN DONE снимает активность и ставит флаг готовности; страховка
   по таймауту 15 с, если DONE потерялся (Wrover перегрузился).
   sendBtmac() — MAC активной цели, ретрай раз в 2 с до ACK «OK BTMAC».
   Список живёт в RAM до ребута: скан — операция «здесь и сейчас»,
   постоянные цели хранятся в NVS Wrover (BTNAME + BTMAC).
   ============================================================ */

#include "options.h"
#include <Arduino.h>      // Serial, Serial1, millis, SERIAL_8N1
#include <cstring>        // strlen, strncmp, strcmp, strchr, memcpy
#include <ctype.h>        // isxdigit
#include "wrlink.h"

namespace wrlink {

static volatile bool s_btout = false;
static volatile bool s_statSeen = false;   // Wrover хоть раз сообщил свой режим (STAT или EVT)
static uint32_t s_lastPoll = 0;            // момент последнего STAT-запроса при буте

/*алиса: имя BT-цели — шлём сразу и ретраим раз в 2 с, пока Wrover не пришлёт
  OK BTNAME. Если Wrover был обесточен в момент сохранения — подтянет имя,
  как только оживёт (вентиль s_statSeen не даёт спамить UART в никуда). */
static char s_btname[33] = "";
static volatile bool s_btnamePending = false;
static uint32_t s_lastBtnameMs = 0;

/* этап 9, шаги 1–2: таблица результатов BT-скана (протокол v1.1) */
struct BtDev { char mac[18]; char name[33]; };
static BtDev s_scan[16];
static int   s_scanCnt = 0;
static volatile bool s_scanActive = false;        // скан запущен, ждём DONE/ERR/таймаут
static volatile bool s_scanReady  = false;        // DONE получен — список готов к выдаче
static uint32_t s_scanStartMs = 0;

/* этап 9, шаг 2: MAC активной цели — ретрай раз в 2 с до ACK «OK BTMAC» */
static char s_btmac[18] = "";
static volatile bool s_btmacPending = false;
static uint32_t s_lastBtmacMs = 0;

/* Б2: императивный коннект — ретрай раз в 2 с до ACK «OK BTCONN» */
static char s_btconn[18] = "";
static volatile bool s_btconnPending = false;
static uint32_t s_lastBtconnMs = 0;


static bool macValid(const char* m) {
  if (!m || strlen(m) != 17) return false;
  for (int i = 0; i < 17; i++) {
    char c = m[i];
    if (i % 3 == 2) { if (c != ':') return false; }
    else if (!isxdigit((unsigned char)c)) return false;
  }
  return true;
}

/* этап 9, шаг 4: метаданные BT (TITLE/ARTIST) и уведомление о смене BT_OUT */
static char s_artist[40], s_title[48];
static volatile bool s_meta = false, s_btoutChanged = false;


/* алиса (Б2): событие коннекта A2DP — строки CONN=1/0 от Wrover */
static volatile int8_t s_connState = -1;
static volatile bool   s_connPending = false;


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

          // алиса (Б2): состояние коннекта A2DP-цели (SOURCE: колонка,
          // SINK: телефон). Одноразовый флаг — заберёт netserver в loop().
          if (!strncmp(line, "CONN=", 5)) {
            s_connState = (line[5] == '1') ? 1 : 0;
            s_connPending = true;
          }

         if (!strncmp(line, "OK BTNAME", 9)) s_btnamePending = false;

          // этап 9, шаги 1–2: приём результатов скана (протокол v1.1)
          if (!strncmp(line, "BTDEV=", 6)) {
            const char* p = line + 6;
            const char* sep = strchr(p, '|');
            if (sep && s_scanCnt < 16) {
              char mac[18], nm[33];
              size_t ml = (size_t)(sep - p);
              if (ml > 0 && ml < sizeof(mac)) {
                memcpy(mac, p, ml); mac[ml] = 0;
                strlcpy(nm, sep + 1, sizeof(nm));
                for (char* q = nm; *q; q++)                 // '|' и непечатные -> пробел
                  if (*q == '|' || (unsigned char)*q < 0x20 || *q == 0x7F) *q = ' ';
                int hit = -1;
                for (int i = 0; i < s_scanCnt; i++)         // дедуп по MAC
                  if (!strcmp(s_scan[i].mac, mac)) { hit = i; break; }
                if (hit >= 0) strlcpy(s_scan[hit].name, nm, sizeof(s_scan[hit].name));
                else {
                  strlcpy(s_scan[s_scanCnt].mac,  mac, sizeof(s_scan[s_scanCnt].mac));
                  strlcpy(s_scan[s_scanCnt].name, nm,  sizeof(s_scan[s_scanCnt].name));
                  s_scanCnt++;
                }
              }
            }
          }
          if (!strncmp(line, "BTSCAN DONE", 11)) { s_scanActive = false; s_scanReady = true; }
          if (!strncmp(line, "ERR BTSCAN", 10))  s_scanActive = false;

          if (!strncmp(line, "OK BTMAC", 8)) s_btmacPending = false;

          // Б2: подтверждение императивного коннекта. ACK — ретрай снят,
          // ERR — цель недостижима, тоже снимаем (перезапустить можно ▶-кнопкой)
          if (!strncmp(line, "OK BTCONN", 9)) s_btconnPending = false;
          if (!strncmp(line, "ERR BTCONN", 10)) {
            s_btconnPending = false;
            Serial.println("[WRLINK] BTCONN rejected by Wrover");
          }



          n = 0;
        }
        continue;
      }
      if (n < sizeof(line) - 1) line[n++] = c;
    }

            if (s_btnamePending && s_statSeen && millis() - s_lastBtnameMs > 2000) {
                s_lastBtnameMs = millis();
                Serial1.printf("BTNAME=%s\n", s_btname);
             }


    // этап 9, шаг 2: ретрай BTMAC, вентиль тот же — не спамить, пока Wrover молчит
    if (s_btmacPending && s_statSeen && millis() - s_lastBtmacMs > 2000) {
      s_lastBtmacMs = millis();
      Serial1.printf("BTMAC=%s\n", s_btmac);
    }

    // Б2: ретрай BTCONN, вентиль тот же
    if (s_btconnPending && s_statSeen && millis() - s_lastBtconnMs > 2000) {
        s_lastBtconnMs = millis();
        Serial1.printf("BTCONN=%s\n", s_btconn);
    }

    // этап 9, шаги 1–2: страховка по таймауту — если BTSCAN DONE потерялся
    // (Wrover перегрузился, строка съедена), снимаем активность сами
    if (s_scanActive && millis() - s_scanStartMs > 15000) {
      s_scanActive = false;
      Serial.println("[WRLINK] BTSCAN timeout, flag cleared");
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
 /* алиса (Б2): выдача события коннекта; true — есть непрочитанное событие */
    bool connPending(int8_t& out) {
      if (!s_connPending) return false;
      out = s_connState;
      s_connPending = false;
      return true;
    }

//алиса: имя BT-цели для BT_OUT (этап 9, шаг 4). ASCII-протокол — до \n,
// непечатные символы заменяем пробелом на всякий случай.
void sendBtname(const char* name) {
  char nm[33];
  strlcpy(nm, name ? name : "", sizeof(nm));
  for (char* p = nm; *p; p++)
    if ((unsigned char)*p < 0x20 || *p == 0x7F) *p = ' ';
  strlcpy(s_btname, nm, sizeof(s_btname));
  s_btnamePending = true;
  s_lastBtnameMs = millis();
  Serial1.printf("BTNAME=%s\n", s_btname);
  Serial.printf("[WRLINK] -> BTNAME %s\n", s_btname);
}

// этап 9, шаги 1–2: BT-скан (протокол v1.1)
void sendBtscan() {
  if (s_scanActive) { Serial.println("[WRLINK] BTSCAN already active, ignored"); return; }
  s_scanActive = true;
  s_scanReady = false;
  s_scanStartMs = millis();
  Serial.println("[WRLINK] -> BTSCAN 1");
  Serial1.println("BTSCAN=1");
}

void scanClear()            { s_scanCnt = 0; s_scanReady = false; }
bool scanReady()            { return s_scanReady; }
int  scanCount()            { return s_scanCnt; }
const char* scanMac(int i)  { return (i >= 0 && i < s_scanCnt) ? s_scan[i].mac  : ""; }
const char* scanName(int i) { return (i >= 0 && i < s_scanCnt) ? s_scan[i].name : ""; }

void sendBtmac(const char* mac) {
  char m[18];
  strlcpy(m, mac ? mac : "", sizeof(m));
  for (char* p = m; *p; p++)                       // непечатные обрезают строку
    if ((unsigned char)*p < 0x20 || *p == 0x7F) { *p = 0; break; }
  if (!macValid(m)) { Serial.printf("[WRLINK] BTMAC bad format: '%s'\n", m); return; }
  strlcpy(s_btmac, m, sizeof(s_btmac));
  s_btmacPending = true;
  s_lastBtmacMs = millis();
  Serial1.printf("BTMAC=%s\n", s_btmac);
  Serial.printf("[WRLINK] -> BTMAC %s\n", s_btmac);
}

// Б2: принудительный коннект по MAC. Отправка сразу, ретрай раз в 2 с до ACK.
// Один нюанс протокола: при том же MAC ретрай безопасен (Wrover идемпотентен),
// при смене цели старый pending перезаписывается — шлём только последнюю команду.
void sendBtconn(const char* mac) {
  char m[18];
  strlcpy(m, mac ? mac : "", sizeof(m));
  for (char* p = m; *p; p++)
    if ((unsigned char)*p < 0x20 || *p == 0x7F) { *p = 0; break; }
  if (!macValid(m)) { Serial.printf("[WRLINK] BTCONN bad format: '%s'\n", m); return; }
  strlcpy(s_btconn, m, sizeof(s_btconn));
  s_btconnPending = true;
  s_lastBtconnMs = millis();
  Serial1.printf("BTCONN=%s\n", s_btconn);
  Serial.printf("[WRLINK] -> BTCONN %s\n", s_btconn);
}



} // namespace wrlink
