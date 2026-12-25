#ifndef OPTIONS_SLAVE_WROVER_H
#define OPTIONS_SLAVE_WROVER_H

// ============================================================
//  ВЫБОР ПЛАТЫ — тот же флаг, что и в проекте S3 (platformio.ini):
//    -D PCB_V1  → ILI9341-плата, I2S: BCLK 19 / LRC 18 / DOUT 25 / DIN 33
//    -D PCB_V2  → ST7735-плата,  I2S: BCLK 26 / LRC 25 / DOUT 23 / DIN 22
// ============================================================
#if !defined(PCB_V1) && !defined(PCB_V2)
  #error "Плата не задана: добавь в platformio.ini build_flags -D PCB_V1 или -D PCB_V2"
#endif

#if defined(PCB_V1)

/* ---------- I2S №1: дуплекс, S3 — мастер / WROVER — слейв ----------
   Блок I2S_NUM_0, режим SLAVE | TX.
   Такты:   BCLK ← S3(38), LRCLK ← S3(39)
   Джамперы разъема I2S: pin 2,3 замкнуть (BCLK), pin 4,5 замкнуть (LCK)
   Данные:  DOUT 25 → DIN S3(8), BT-поток в е-радио
            (джампер разъема I2S: pin 6,7 замкнуть — DIN DAC) */
#define I2S_BCLK            19    // ← BCLK - такт от S3 (38)
#define I2S_LRC             18    // ← LRCLK - выбор канала левый/правый от S3 (39)
#define I2S_DOUT            25    // → DIN S3 (8)

/* ---------- I2S №2: приём радио-потока от S3 (маршрут «радио → BT») ----------
   Блок I2S_NUM_1, режим SLAVE | RX. Такты те же BCLK(19)/LRC(18) от S3 —
   оба блока Wrover — слейвы одного мастера. */
#define I2S2_DIN            33    // ← DOUT S3 (47), радио-поток для ретрансляции по BT

/* ---------- UART1: командный канал Wrover ↔ S3 ----------
     Wrover TX(22) → S3 RX(18)
     Wrover RX(21) ← S3 TX(17) */
#define UART_FROM_MASTER_RX 21   // RX1: команды S3 → Wrover (его TX, GPIO17)
#define UART_TO_MASTER_TX   22   // TX1: ответы Wrover → S3 (его RX, GPIO18)

/* ---------- Свободные пины — подстраховка ----------
   Комментарий разработчика (PCB v1): инициализировать как входы
   36, 39, 34, 32, 26, 27, 13, 23, 5.
   Вход точно мешать не будет... а вот просто подвешенная нога — неизвестно.
   Это подстраховаться. ВНИМАНИЕ: это инициализация пинов в коде setup(),
   макросами не решается — когда дойдём, сделаем отдельным шагом. */
// Свободны на v1: GPIO36, 39, 34, 32, 26, 27, 13, 23, 5 (+ GPIO4 — WLED)
// WLED (330) на GPIO4 — управление в проекте Wrover, макрос добавим,
// когда посмотрим, как он читается в коде слейва.

#elif defined(PCB_V2)

/* ---------- I2S №1: дуплекс, S3 — мастер / WROVER -слейв ----------
   Блок I2S_NUM_0, режим SLAVE | TX:
   Такты:   BCLK ← S3(38) · LRCLK ← S3(39)
   Данные:  DOUT 23 → DIN S3(47), BT-поток в е-радио
*/
#define I2S_BCLK            26    // ← BCLK - такт от S3 (38)
#define I2S_LRC             25    // ← LRCLK - выбор канала левый/правый от S3 (39)
#define I2S_DOUT            23    // → DIN S3 (47)

/* ---------- I2S №2: приём радио-потока от S3 (маршрут «радио → BT») ----------
   Блок I2S_NUM_1, режим SLAVE | RX. Такты те же BCLK(26)/LRC(25) от S3 —
   оба блока Wrover — слейвы одного мастера.
   Джампер: DOUT S3(45) → Wrover(22), врезан параллельно DIN ЦАПа —
   S3 ничего не переключает, маршрут выбирается на стороне Wrover по UART. */
#define I2S2_DIN            22    // ← DOUT S3 (45), радио-поток для ретрансляции по BT

/* ---------- UART1: командный канал Wrover ↔ S3 ----------
     Wrover TX(32) → S3 RX(18)
     Wrover RX(33) ← S3 TX(17) */
#define UART_FROM_MASTER_RX 33   // RX1: команды S3 → Wrover (его TX, GPIO17)
#define UART_TO_MASTER_TX   32   // TX1: ответы Wrover → S3 (его RX, GPIO18)

#endif

#endif
