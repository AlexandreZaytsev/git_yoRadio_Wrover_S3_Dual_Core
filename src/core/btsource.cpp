/* ============================================================
   btsource.cpp — BT-источник основной прошивки (этап 8, шаги 2–5)

   Общая картина:
     Телефон по A2DP играет в Wrover (BT-приёмник), Wrover отдаёт
     поток в I2S-слейве. S3 — мастер шины (BCLK/LRC), RX-плечо
     (DIN) принимает 16 бит / стерео / 44100 Гц. Модуль разбирает
     поток и подаёт его в Player через btPlaySample() — там
     громкость/баланс/IIR/VU/мьют, как у радио и SD.

   Архитектура — две задачи + главная:
     bt_writer (core 0): i2s_read(DIN) -> кольцевой буфер 32 КБ;
        заодно детектор «живого» звука (ненулевые сэмплы).
     bt_reader (core 1): кольцо -> btPlaySample() блоками по 128
        кадров; префилл ~93 мс перед стартом вывода (с лимитом
        1 с — если Wrover молчит, не ждём вечно).
     главная задача: btsource::service() из Player::loop —
        дисплей/конфиг/статусы трогаем только отсюда.

   Адаптация тактов: кварцы Wrover и S3 расходятся ~80 ppm.
     fill > HIGH_BYTES -> поглотить кадр (drop);
     fill < LOW_BYTES  -> повторить последний кадр (insert).
     Счётчики ins/drop/lost/pauses — в лог раз в 5 с.

   Паузы (шаг 5) — мягкие: задачи BT живут, писатель не заливает
     кольцо, читатель выбрасывает приходящее и кормит вывод
     нулями (VU честно гаснет, а не замирает):
     - ручная (клик энкодера, флаг s_manPaused) — снимается кликом;
     - авто (тишина Wrover > SILENCE_MS = 3 с) — снимается
       возвратом живого потока или кликом.
     Оба перехода — applyPause()/applyResume(), зовутся только
     из главной задачи.

   Старт: drainRx() вычищает накопленную DMA-тишину (~32 КБ) до
     снятия флага — иначе первый рывок зальёт нули в кольцо
     (lost=N). Состояние детектора сбрасывается, s_lastData
     получает льготный период до первых живых данных.

   Статусы (шаг 3): PLAYING/STOPPED через btSetStatus + PSTART/
     PSTOP (дисплей и вебморда), заголовок «Bluetooth A2DP» /
     «STOPPED», smartstart 1/0 — после ресета автостарт
     сохранённого режима (см. audioroute::begin()).
   ============================================================ */

/* ============================================================
   btsource.cpp — BT-источник основной прошивки (этап 8, шаг 5)

   Перенос теста 04 (ring + adaptive, drop=0):
     - bt_writer (core 0): i2s_read(DIN <- Wrover) -> кольцевой буфер;
     - bt_reader (core 1): кольцо -> Player::btPlaySample()
       (там же громкость/баланс/IIR/VU/мьют — как у радио и SD);
     - адаптация: fill > HIGH -> поглотить кадр (drop),
                  fill < LOW  -> повторить последний кадр (insert).
       Съедает остаточный дрейф ~80 ppm между кварцами Wrover и S3.

   Пауза (этап 8, шаг 5): мягкая — задачи BT живут, читатель
   выбрасывает приходящее и кормит вывод нулями. Ручная пауза
   (клик) и авто-пауза (тишина Wrover > SILENCE_MS) различаются
   флагом s_manPaused; клик будит в обоих случаях.

   Формат: 16 бит, стерео, 44100 Гц (как в тесте 04).
   ============================================================ */
#include "options.h"
#include "config.h"
#include "player.h"
#include "netserver.h"
#include "display.h"
#include "btsource.h"
#include "../pluginsManager/pluginsManager.h"
#include "../displays/tools/l10n.h"

namespace btsource {

/* ---------- параметры (из теста 04) ---------- */
static const uint32_t RING_FRAMES = 8192;              // 32 КБ, ~186 мс @ 44.1k
static const uint32_t RING_BYTES  = RING_FRAMES * 4;   // стерео 16 бит
static const uint32_t PREFILL     = 4096 * 4;          // ~93 мс перед стартом вывода
static const uint32_t LOW_BYTES   = 2048 * 4;          // ниже — вставки
static const uint32_t HIGH_BYTES  = 6144 * 4;          // выше — поглощения
static const uint32_t BLK_BYTES   = 512;               // блок читателя: 128 кадров

/* ---------- один писатель / один читатель, индексы растут вечно ---------- */
struct Ring {
    uint8_t buf[RING_BYTES];
    volatile uint32_t rd, wr;
    inline uint32_t avail() const { return wr - rd; }
    inline uint32_t freeb() const { return RING_BYTES - (wr - rd); }
    size_t put(const uint8_t* src, size_t len) {
        if (len > freeb()) len = freeb();
        if (!len) return 0;
        uint32_t w = wr & (RING_BYTES - 1);
        size_t n1 = (RING_BYTES - w < len) ? (RING_BYTES - w) : len;
        memcpy(buf + w, src, n1);
        memcpy(buf, src + n1, len - n1);
        wr += len;
        return len;
    }
    size_t get(uint8_t* dst, size_t len) {
        if (len > avail()) len = avail();
        if (!len) return 0;
        uint32_t r = rd & (RING_BYTES - 1);
        size_t n1 = (RING_BYTES - r < len) ? (RING_BYTES - r) : len;
        memcpy(dst, buf + r, n1);
        memcpy(dst + n1, buf, len - n1);
        rd += len;
        return len;
    }
};

static Ring* s_ring = nullptr;              // выделяется при первом start()
static volatile bool s_running = false;
static volatile bool s_tasksOn = false;
static volatile uint32_t s_ins = 0, s_drops = 0, s_lost = 0, s_pauses = 0;
static uint8_t s_port = 0;
static TaskHandle_t s_wr = nullptr, s_rd = nullptr;

/* ---------- этап 8, шаг 4: авто-пауза при молчании Wrover ----------
   Телефон ушёл из зоны связи или поставил паузу: писатель перестаёт
   видеть ненулевые данные, через SILENCE_MS просим главную задачу
   перевести источник в паузу. Возврат живых данных — обратный переход.
   Флаги трогают только задачи BT, дисплей/конфиг — только service()
   из главной задачи (Player::loop). */
static const uint32_t SILENCE_MS = 3000;      // порог тишины
static volatile uint32_t s_lastData = 0;      // millis() последнего ненулевого блока
static volatile bool s_needPause = false;     // тишина превысила порог — просим паузу
static volatile bool s_needResume = false;    // данные вернулись после авто-паузы
static volatile bool s_paused = false;        // пауза активна (ручная или авто)

/* ---------- этап 8, шаг 5: различаем ручную и авто-паузу ---------- */
static volatile bool s_manPaused = false;     // пауза поставлена вручную (клик)

/* ---------- дренаж накопленной DMA-тишины ----------
   Пока BT-источник выключен, S3-мастер продолжает тактировать шину,
   Wrover-слейв шлёт нули, RX-DMA их копит (~32 КБ). Если не вычистить,
   writer первым рывком зальёт это в кольцо — отсюда lost=N при старте.
   Читаем и выбрасываем, пока DMA не опустеет: признак — чтение
   вернуло меньше полного блока. Задачи в это время спят (s_running=false). */
static void drainRx() {
    static uint8_t trash[1024];
    uint32_t deadline = millis() + 200;              // страховка от зависания
    while (millis() < deadline) {
        size_t n = 0;
        esp_err_t e = i2s_read((i2s_port_t)s_port, trash, sizeof(trash), &n, pdMS_TO_TICKS(10));
        if (e != ESP_OK) return;
        if (n < sizeof(trash)) break;                // вычерпали — дальше реальный поток
    }
}

/* ---------- этап 8, шаг 5: единые переходы пауза/продолжение ----------
   Зовутся только из главной задачи: toggle() — из обработчика очереди
   плеера, service() — из Player::loop. Мягкая пауза: задачи BT живут,
   читатель выбрасывает приходящее и кормит вывод нулями. */
static void applyPause(bool manual) {
    s_paused = true;
    s_manPaused = manual;
    s_needPause = false;
    s_needResume = false;
    player.setOutputPins(false);
    player.m_f_extVU = false;
    player.btSetStatus(STOPPED);
    display.putRequest(PSTOP);
    netserver.requestOnChange(MODE, 0);
    config.setSmartStart(0);
   // config.setTitle(LANG::const_PlStopped);
    if (player_on_stop_play) player_on_stop_play();
    pm.on_stop_play();
}

static void applyResume() {
    s_paused = false;
    s_manPaused = false;
    s_needResume = false;
    player.setOutputPins(true);
    player.m_f_extVU = true;
    player.btSetStatus(PLAYING);
    display.putRequest(PSTART);
    netserver.requestOnChange(MODE, 0);
    config.setSmartStart(1);
  //  config.setTitle("Bluetooth A2DP");
    if (player_on_start_play) player_on_start_play();
    pm.on_start_play();
}

/* ---------- задача-писатель: I2S RX -> кольцо ---------- */
static void writerTask(void*) {
    static uint8_t rb[1024];
    for (;;) {
        if (!s_running) { vTaskDelay(pdMS_TO_TICKS(50)); continue; }
        size_t n = 0;
        esp_err_t e = i2s_read((i2s_port_t)s_port, rb, sizeof(rb), &n, pdMS_TO_TICKS(100));
        if (e == ESP_OK && n > 0) {
            // этап 8, шаг 5: следим за живым звуком; на паузе кольцо не заливаем
            bool live = false;
            for (size_t i = 0; i + 1 < n; i += 2) {
                if (rb[i] || rb[i + 1]) { live = true; break; }
            }
            if (live) {
                s_lastData = millis();
                if (s_paused) s_needResume = true;    // телефон вернулся (для авто-паузы)
            }
            if (!s_paused) {
                size_t put = s_ring->put(rb, n);
                if (put < n) s_lost += (uint32_t)(n - put);   // кольцо переполнено
            }
        }
        // n == 0: Wrover молчит/выключен — ждём дальше
    }
}

/* ---------- задача-читатель: кольцо -> btPlaySample + адаптация ---------- */
static void readerTask(void*) {
    static uint8_t blk[BLK_BYTES];
    uint32_t lastStat = millis();
    for (;;) {
        if (!s_running) { vTaskDelay(pdMS_TO_TICKS(50)); continue; }

        // этап 8, шаг 5: пауза — приходящее выбрасываем, вывод кормим нулями
        if (s_paused) {
            s_ring->rd = s_ring->wr;
            int16_t zero[2] = { 0, 0 };
            for (int i = 0; i < 32; i++) player.btPlaySample(zero);
            vTaskDelay(pdMS_TO_TICKS(5));
            uint32_t nowP = millis();
            if (nowP - lastStat > 5000) {
                lastStat = nowP;
                Serial.printf("[BTSRC] пауза fill=%u ins=%u drop=%u lost=%u pauses=%u\n",
                              (unsigned)(s_ring->avail() / 4), (unsigned)s_ins,
                              (unsigned)s_drops, (unsigned)s_lost, (unsigned)s_pauses);
            }
            continue;
        }

        // этап 8, шаг 4: префилл ~93 мс; если Wrover молчит — не ждём вечно,
        // поднимаем вывод нулями, VU честно гаснет
        uint32_t pf0 = millis();
        while (s_running && s_ring->avail() < PREFILL) {
            if (millis() - pf0 > 1000) break;
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        if (!s_running) continue;

        size_t n = s_ring->get(blk, sizeof(blk));
        int frames = n / 4;
        int16_t* p = (int16_t*)blk;
        for (int i = 0; i < frames; i++) {
            int16_t pair[2] = { p[2 * i], p[2 * i + 1] };
            player.btPlaySample(pair);
        }

        uint32_t fill = s_ring->avail();
        if (fill > HIGH_BYTES) {
            uint8_t skip[4];                    // переполнение: поглотить кадр
            if (s_ring->get(skip, 4) == 4) s_drops++;
        } else if (frames > 0 && fill < LOW_BYTES) {
            int16_t pair[2] = { p[2 * (frames - 1)], p[2 * (frames - 1) + 1] };
            player.btPlaySample(pair);           // опустошение: повтор кадра
            s_ins++;
        } else if (frames == 0) {
            s_pauses++;                         // кольцо пусто: тишина (tx_desc_auto_clear)
            // этап 8, шаг 4: кормим вывод нулями — VU гаснет, а не замирает
            int16_t zero[2] = { 0, 0 };
            for (int i = 0; i < 32; i++) player.btPlaySample(zero);
            vTaskDelay(pdMS_TO_TICKS(5));
        }

        // этап 8, шаг 4: молчим дольше порога — просим главную задачу поставить паузу
        if (s_running && !s_paused && s_lastData && millis() - s_lastData > SILENCE_MS) {
            s_needPause = true;
        }

        uint32_t now = millis();
        if (now - lastStat > 5000) {
            lastStat = now;
            Serial.printf("[BTSRC] fill=%u ins=%u drop=%u lost=%u pauses=%u\n",
                          (unsigned)(s_ring->avail() / 4), (unsigned)s_ins,
                          (unsigned)s_drops, (unsigned)s_lost, (unsigned)s_pauses);
        }
    }
}

/* ---------- публичный API ---------- */

void start() {
    if (s_running) return;
    if (!s_ring) {
        s_ring = (Ring*)malloc(sizeof(Ring));
        if (!s_ring) { Serial.println("[BTSRC] нет памяти под кольцевой буфер"); return; }
    }
    if (!s_tasksOn) {
        s_port = player.getI2sPort();
        xTaskCreatePinnedToCore(writerTask, "bt_wr", 4096, NULL, 2, &s_wr, 0);
        xTaskCreatePinnedToCore(readerTask, "bt_rd", 4096, NULL, 1, &s_rd, 1);
        s_tasksOn = true;
    }
    // частота потока от Wrover — 44100 (как в тесте 04); выставляем явно
    if (player.getSampleRate() != 44100) player.btSetSampleRate(44100);

    // Доводка: вычистить накопленную DMA-тишину ДО снятия флага.
    // Задачи ещё спят, кольцо уже пусто — writer начнёт только с живого потока.
    drainRx();

    s_ins = s_drops = s_lost = s_pauses = 0;

    // этап 8, шаг 5: чистое состояние детектора тишины и пауз
    s_paused = s_manPaused = s_needPause = s_needResume = false;
    s_lastData = millis();          // льготный период до первых живых данных

    s_ring->rd = s_ring->wr = 0;   // сброс ДО снятия флага — задачи спят
    s_running = true;

    player.m_f_extVU = true;     // VU кормим сами, loop() пусть не трогает

    player.setOutputPins(true);
    if (player_on_start_play) player_on_start_play();
    pm.on_start_play();
  //  config.setTitle("Bluetooth A2DP");

    // этап 8, шаг 3: плеер формально «играет» — иначе вебморда показывает
    // STOPPED, а дисплей прячет VU-метр (он привязан к PSTART/PSTOP)
    player.btSetStatus(PLAYING);
    display.putRequest(PSTART);
    netserver.requestOnChange(MODE, 0);

    // этап 8, шаг 3: как configPostPlaying у радио — ресет во время BT
    // даёт после ребута автостарт сохранённого режима
    config.setSmartStart(1);

    Serial.println("[BTSRC] start: приём активен, ждём префилл");
}

void stop() {
    if (!s_tasksOn) return;        // BT ни разу не запускался — делать нечего
    s_running = false;
    // этап 8, шаг 5: погасить состояние детектора тишины и пауз
    s_paused = s_manPaused = s_needPause = s_needResume = false;
    vTaskDelay(pdMS_TO_TICKS(150)); // > таймаута i2s_read: обе задачи гарантированно спят
    player.setOutputPins(false);

    player.m_f_extVU = false;    // VU больше не наш — Audio::loop волен гасить

    // этап 8, шаг 3: статус и VU — в честное «стоит» до старта следующего источника
    player.btSetStatus(STOPPED);
    display.putRequest(PSTOP);
    netserver.requestOnChange(MODE, 0);

    config.setSmartStart(0);

    if (player_on_stop_play) player_on_stop_play();
    pm.on_stop_play();
    Serial.printf("[BTSRC] stop: ins=%u drop=%u lost=%u pauses=%u\n",
                  (unsigned)s_ins, (unsigned)s_drops, (unsigned)s_lost, (unsigned)s_pauses);
}

/* ---------- этап 8, шаг 5: клик = пауза/продолжение ----------
   Играющий BT -> мягкая пауза (с заголовком «STOPPED»).
   BT на паузе (ручной или авто) -> продолжаем. BT выключен -> start(). */
void toggle() {
    if (!s_tasksOn) { start(); return; }
    if (s_paused)          applyResume();
    else if (s_running)    applyPause(true);
    else                   start();
}

/* ---------- этап 8, шаг 5: авто-пауза/возобновление ----------
   Ручная пауза (s_manPaused) живёт, пока пользователь не кликнет.
   Авто-пауза снимается возвратом живого потока или кликом. */
void service() {
    if (!s_running) return;
    if (!s_paused && s_needPause) {
        applyPause(false);
        Serial.println("[BTSRC] тишина > авто-пауза (Wrover молчит)");
    } else if (s_paused && !s_manPaused && s_needResume) {
        applyResume();
        Serial.println("[BTSRC] поток вернулся — продолжаем");
    }
}

bool running()    { return s_running; }
bool active()     { return s_running && s_ring && s_ring->avail() > 0; }

bool liveRecent(uint32_t ms) {
  if (!s_running || !s_lastData) return false;
  return (int32_t)(millis() - s_lastData) < (int32_t)ms;
}

bool autoPaused() { return s_paused; }          // любая пауза: ручная или авто

void requestResume() {
    if (s_paused) { s_manPaused = false; s_needResume = true; }   // разрулит service()/applyResume
}

uint32_t inserts() { return s_ins; }
uint32_t drops()   { return s_drops; }
uint32_t lost()    { return s_lost; }

} // namespace btsource
