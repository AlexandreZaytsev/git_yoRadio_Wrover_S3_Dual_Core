#ifndef OPTIONS_MASTER_S3_H
#define OPTIONS_MASTER_S3_H

/*******************************************************
 ESP32-S3-WROOM-1 N16R8 (16MB Flash, 8MB OPI PSRAM)

 Раскладка GPIO:
   GPIO 22-25 — заняты OPI flash
   GPIO 26-32 — заняты OPI PSRAM
   GPIO 33-37 — заняты OPI PSRAM
   GPIO 19-20 — заняты USB
   Свободны: 0,1,2,3,4,5,6,7,8,9,10,11,13,14,15,16,17,18,21,38-48
   Примечания:
     - 12 отдан TFT_CLK;
     - 45 — страповый пин (VDD_SPI), после старта — обычный выход
       (PCB_V1: свободен, PCB_V2: DOUT);
     - 46 — страповый, но как выход после старта можно — см. AMP MUTE.
********************************************************/

// ============================================================
//  ВЫБОР ПЛАТЫ — задаётся из platformio.ini (build_flags):
//    -D PCB_V1  → ILI9341, I2S DOUT S3(47)→Wrover(33), DIN S3(8)←Wrover(25)
//    -D PCB_V2  → ST7735,  I2S DOUT S3(45)→Wrover(22), DIN S3(47)←Wrover(23)
// ============================================================
#if !defined(PCB_V1) && !defined(PCB_V2)
  #error "Плата не задана: добавь в platformio.ini build_flags -D PCB_V1 или -D PCB_V2"
#endif

#define L10N_LANGUAGE       RU

#if defined(PCB_V1)

/* ---------- Дисплей ILI9341 (SPI) — PCB v1 ---------- */
#define DSP_MODEL DSP_ILI9341          // 320x240 IPS/SPI
// DTYPE здесь не нужен — это подмодель ST7735, для ILI9341 не определяется

#define TFT_MISO            13   // SDO — на ILI9341 разведён (в v2 на ST7735 стояло -1: вывода нет)
#define TFT_MOSI            11   // SDA
#define TFT_CLK             12   // SCK
#define TFT_ROTATE          2
#define TFT_CS              10   // CS
#define TFT_RST             -1   // припаяно к EN — сброс вместе с платой
#define TFT_DC              9    // A0
#define BRIGHTNESS_PIN      14   // LED

/* ---------- I2S №1: дуплекс, S3 — мастер / WROVER — слейв / DAC — слейв ----------
   Такты:   BCLK S3(38) → Wrover(19), DAC — джампер разъема I2S: pin 2,3 замкнуть
            LRCLK S3(39) → Wrover(18), DAC — джампер разъема I2S: pin 4,5 замкнуть
   Данные:  DOUT S3(47) → DIN Wrover(33), DAC — джампер разъема I2S: pin 6,7 замкнуть
            DIN S3(8) ← DOUT Wrover(25) — BT-поток
*/
#define I2S_BCLK            38  // → BCLK шины (источник такта — S3) → Wrover(19), DAC
#define I2S_LRC             39  // → LRCLK шины (источник — S3) → Wrover(18), DAC
#define I2S_DOUT            47  // → DIN Wrover(33), DAC(DIN)
#define I2S_DIN             8   // ← DOUT Wrover(25), BT-поток

/* ---------- Энкодер 1: громкость ---------- */
#define ENC_BTNL            2    // s1
#define ENC_BTNB            1    // кнопка
#define ENC_BTNR            40   // s2
#define ENC_HALFQUARD       true

/* ---------- Энкодер 2: список станций ---------- */
#define ENC2_BTNL           42   // s1
#define ENC2_BTNB           41   // s2
#define ENC2_BTNR           21   // кнопка (KEY)
#define ENC2_HALFQUARD      false

#elif defined(PCB_V2)

/* ---------- Дисплей ST7735 (SPI) — PCB v2, рабочая конфигурация ---------- */
#define DSP_MODEL DSP_ST7735
/*
Запишите себе на память: патч живёт в .pio\libdeps и при pio pkg update затрётся — тогда повторите две правки по ST77XX_DISPON.
Adafruit_ST7735.cpp
мелькает кадр из памяти
фикс
 // ST77XX_DISPON, ST_CMD_DELAY, // 18: Main screen turn on, no args, delay
 // ST77XX_DISPON, ST_CMD_DELAY, // 4: Main screen turn on, no args w/delay

 Уберите строку 255 }, — вместо неё просто }, (или 0 },);
Уменьшите счётчик команд в шапке таблицы: в Bcmd было 18, → поставьте 17,; в Rcmd3 было 4, → поставьте 3,.
На память после коммита
Патч библиотеки (Adafruit_ST7735.cpp: счётчики 17/3, DISPON убран из Bcmd и Rcmd3) живёт в .pio\libdeps и затрётся при pio pkg update — повторить правку, вспышка вернётся именно с ней.
Белый лист ~1,4 с при старте — физика ST7735 до инициализации, не баг, оставляем как есть.
DISPOFF = белый, не чёрный на вашей панели — знание пригодится, когда дойдём до смены страниц: гашение панели для сокрытия отрисовки не сработает, будем убирать двухпроходность (clearDsp + виджеты) иначе.
Радио играет, бут чистый, шесть часов без пропаж — прибор в рабочем состоянии. Если сегменты заявятся, вы знаете протокол: время с экрана, 30–60 строк лога, маркер обратно первой строкой
*/

// подмодель — выбери под свой экран:
#define DTYPE INITR_BLACKTAB       // 1.8" 160x128 (по умолчанию)
//#define DTYPE INITR_144GREENTAB  // 1.44" 128x128
//#define DTYPE INITR_MINI160x80   // 0.96" 160x80 (ST7735S)

/* ---------- TFT DISPLAY (SPI) ---------- */
#define TFT_MISO            -1   //13 на плате дисплея ST7735 нет этого вывода
#define TFT_MOSI            11   //SDA
#define TFT_CLK             12   //SCK
#define TFT_ROTATE          2
#define TFT_CS              10   //cs
#define TFT_RST             -1   // припаяно к EN — сброс вместе с платой
#define TFT_DC              9    //A0
#define BRIGHTNESS_PIN      14   //LED

/* ---------- I2S №1: дуплекс, S3 — мастер / WROVER -слейв / DAC - слейв ----------
   Такты:   BCLK S3(38) → Wrover(26), DAC;  LRCLK S3(39) → Wrover(25), DAC
   Данные:  DOUT S3(45) → DAC PCM5102 и → Wrover(22) параллельно (маршрут «радио → BT»)
            DIN S3(47) ← Wrover(23), BT-поток

   Проверено на стенде: 47/8 звучало чуть чище (наводка на DIN от тактовых
   линий), но 45/47 оставлено как боевая разводка — на печатной плате щелчки
   уйдут, а перенос пинов дороже.
*/
#define I2S_BCLK            38  // → BCLK шины (источник такта — S3) → Wrover(26), DAC
#define I2S_LRC             39  // → LRCLK шины (источник — S3) → Wrover(25), DAC
#define I2S_DOUT            45  // → DOUT - ЦАП DAC PCM5102. 45 — страповый (VDD_SPI), после старта — обычный выход
#define I2S_DIN             47  // ← DOUT Wrover (23), приём BT-потока

/* ---------- Энкодер 1: громкость ---------- */
#define ENC_BTNL            2    // s1
#define ENC_BTNB            1    // кнопка
#define ENC_BTNR            42   // s2
#define ENC_HALFQUARD       true

/* ---------- Энкодер 2: список станций ---------- */
#define ENC2_BTNL           40   // s1
#define ENC2_BTNB           41   // s2
#define ENC2_BTNR           21   // кнопка (KEY)
#define ENC2_HALFQUARD      false

#endif // выбор платы

/* ---------- VS1053 — отключён (255) ---------- */
#define VS1053_CS           255

/* ---------- I2C — не используется ---------- */

/* ---------- ИК-приёмник ---------- */
#define IR_PIN              3
#define IR_TIMEOUT          80

/* ---------- TOUCHSCREEN — не используется ---------- */
#define TS_CS               255
#define TS_SDA              255
#define TS_SCL              255
#define TS_INT              255
#define TS_RST              255

/* ---------- SDCARD (SDIO, slot 0) ---------- */
#define SDIO_SCK    7
#define SDIO_CMD    6
#define SDIO_D0     15
#define SDIO_D1     16
#define SDIO_D2     4
#define SDIO_D3     5
// SDC_CS: реального CS в SDIO нет, но значение !=255 нужно, чтобы
// включилась компиляция USE_SD. Ставим заведомо несуществующий GPIO 49 —
// пин никуда не подключается и ни с чем не конфликтует.
#define SDC_CS      49

/* ---------- AMP MUTE — управление усилителем PAM8406 ---------- */
#ifndef AMP_MUTE_GPIO
  #define AMP_MUTE_GPIO       46
#endif
#define AMP_MUTE_ACTIVE_HIGH   true
#define AMP_MUTE_UNMUTE_DELAY  100

/* ---------- Громкость: программный предел и подсветка перегруза ---------- */
#define MAX_VOL 190
#ifndef VOL_OVER_COLOR
  #define VOL_OVER_COLOR 0xF800   // RGB565, красный
#endif

/* ---------- Встроенный RGB-LED ----------
   PCB_V2: WLED(330) на GPIO48 — сейчас отключён (USE_BUILTIN_LED false).
   PCB_V1: WLED(330) на GPIO4 WROVER — со стороны S3 не управляется,
   смотри options_slave_wrover.h. */
#define USE_BUILTIN_LED       false //для ядра 3
#define LED_BUILTIN_S3        255   //для ядра 3

#define USE_FBUFFER false
#define FULL_SCR_CLOCK false
//#define CORE_STACK_SIZE  1024*16   // тест: 16 КБ вместо 4
//#define DEF_SPI_FREQ    20000000UL

/* ---------- Этап 3: RX-дебаг (полный дуплекс) ---------- */
//#define I2S_RX_DEBUG        1

/* ---------- UART1: командный канал S3 ↔ Wrover ----------
   Кросс-соединение (TX одного → RX другого):
     PCB_V1: S3 TX(17) → Wrover RX(21);  Wrover TX(22) → S3 RX(18)
     PCB_V2: S3 TX(17) → Wrover RX(33);  Wrover TX(32) → S3 RX(18)
   Скорость и протокол — по договорённости с прошивкой слейва. */
#define UART_TO_SLAVE_TX    17   // TX1: команды S3 → Wrover
#define UART_FROM_SLAVE_RX  18   // RX1: ответы Wrover → S3

#endif
