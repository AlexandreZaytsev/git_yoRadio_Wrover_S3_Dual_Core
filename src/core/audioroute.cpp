/* ============================================================
   audioroute.cpp — маршрутизатор аудиоисточников (этап 7–8)

   См. описание в audioroute.h. Здесь — таблица источников и
   механика переключения: stop() активного источника, затем
   begin() нового; сохранение выбора в конфиг; восстановление
   источника при загрузке по smartstart/сохранённому режиму.

   Важно: переключение выполняется в контексте главной задачи
   (Player::loop / очередь команд) — не из задач BT.
   ============================================================ */
/* ============================================================
   audioroute.cpp — реализация маршрутизатора аудио

   Сшивка (вместо TODO-заглушек):
   (1) конфиг: config.store.audioSource / audioSink (CONFIG_VERSION 6)
   (2) доступность SD: sdman.ready && sdman.cardPresent()
   (3) тракт потребителя: хук, в single core пусто (dual core — этап 4)
   (4) останов/запуск: идиома resetPlayer() — resetQueue +
       PR_STOP + разовый player.loop()

   Этап 9, шаг 2 — Р1, чистые оси: setSink() меняет ТОЛЬКО потребителя,
   setSource() — только источник. Оси не тянут друг друга. Единственное
   исключение — вынужденный случай в setSink(): включение BT_OUT при
   активном BT-входе (комбинация запрещена валидатором) — тихий возврат
   откат-источника, иначе ось потребителя упиралась бы в [ROUTE] отказ.
   ============================================================ */
#include "audioroute.h"
#include "options.h"
#include "config.h"
#include "player.h"
#include "sdmanager.h"

#include "network.h"
#include "btsource.h"

#include "wrlink.h"
#include "ampmute.h"
#include "display.h"

namespace audioroute {

static AudioSource s_source = AudioSource::RADIO;
static AudioSink   s_sink   = AudioSink::LOCAL;
static uint32_t s_lastTry = 0;   // reconcile: время последней попытки догнать Wrover
static uint8_t  s_tries   = 0;   // reconcile: счётчик попыток (сбрасывается в setSink)

/* --- Этап 9, шаг 2 (Р1): откат-источник для вынужденного случая
   BT_OUT при активном BT-входе (см. setSink). Грейс-механика A'
   удалена: оси чистые, источник при тогле не трогается. --- */
static AudioSource s_fallbackSrc = AudioSource::RADIO;


// алиса: программный мьют. Громкость конфига не трогаем — кодек глушится
// через Player::volToI2S(), поэтому флаг переживает старт трека и любые
// переустановки громкости, а статус/слайдер продолжают показывать реальное значение.
static bool s_muted = false;

bool setMuted(bool m) {
  if (s_muted == m) return true;
  s_muted = m;
  // переустановка громкости кодека: при мьюте volToI2S даст 0,
  // при снятии вернёт громкость из конфига. Идём через очередь плеера.
  player.sendCommand({PR_VOL, config.store.volume});
  return true;
}

bool muted() { return s_muted; }





/* ---------- (2) доступность источников/потребителей ---------- */

/*
static bool sdAvailable() {
#if SDC_CS != 255
  return sdman.ready && sdman.cardPresent();
#else
  return false;
#endif
}
*/
static bool sdAvailable() {
#if SDC_CS != 255
  if (sdman.ready) return sdman.cardPresent();
  // SD ещё не монтировалась (на буте монтируется только в SD-режиме):
  // первая проверка в цикле монтирует карту один раз — дальше она
  // остаётся смонтированной и в цикле.
  static bool tried = false;
  if (tried) return false;
  tried = true;
  if (!sdman.start()) return false;
  return sdman.cardPresent();
#else
  return false;
#endif
}


static bool srcAllowed(AudioSource s) {
  switch (s) {
    case AudioSource::RADIO: return true;  // сеть решает сама: свои ошибки коннекта отработает плеер
    case AudioSource::SD:    return sdAvailable();
		case AudioSource::BT:
			#if defined(I2S_DIN) && I2S_DIN != 255
      	return true;  // этап 8, шаг 2: BT-приём через кольцевой буфер (тест 04)
			#else
      	return false; // на этой сборке BT-приёма нет
			#endif
  }
  return false;
}

/*
static bool sinkAllowed(AudioSink k) {
  switch (k) {
    case AudioSink::LOCAL:   return true;
    case AudioSink::BT_A2DP: return false; // dual core: этап 4
  }
  return false;
}
*/
static bool sinkAllowed(AudioSink k) {
  switch (k) {
    case AudioSink::LOCAL:   return true;
    case AudioSink::BT_A2DP:
      #if defined(I2S_DOUT) && I2S_DOUT != 255
        return true;  // этап 9, шаг 2: BT-выдача через Wrover (тест 06)
      #else
        return false; // на этой сборке BT-выдачи нет
      #endif
  }
  return false;
}

/* Валидация комбинаций: Wrover не может быть одновременно A2DP-приёмником
   (источник BT для S3) и A2DP-передатчиком (потребитель BT_OUT). */
static bool routeValid(AudioSource s, AudioSink k) {
  return !(s == AudioSource::BT && k == AudioSink::BT_A2DP);
}


/* ---------- (4) единые точки останова и запуска ---------- */

static void stopCurrent() {
  if (!player.isRunning()) return;   // уже тихо — нечего останавливать
  player.resetQueue();               // несработавшие чужие команды — вон
  player.sendCommand({PR_STOP, 0});
  player.loop();                     // та же идиома, что в resetPlayer(): разово прокрутить очередь
}

static void startSource(AudioSource s) {

  if (s == AudioSource::BT) {
    // BT-источник не идёт через плеер: плеер уже заглушен (stopCurrent),
    // btsource сам держит I2S-приём с Wrover и вывод через playSample.
    btsource::start();
    return;
  }
  // Переход от BT к радио/SD: BT-задачи глушим ДО старта нового источника
	btsource::stop();

  int want = (s == AudioSource::SD) ? PM_SDCARD : PM_WEB;
  if (config.getMode() != want) {
    config.changeMode(want);
    config.initPlaylistMode();       // плейлист должен смотреть в файл нужного режима
  }
  player.sendCommand({PR_PLAY, config.lastStation()});
}

/* ---------- (3) применение маршрута ---------- */

/* Ось «потребитель»: тихая операция — пин mute + UART Wrover.
   Поток источникa не трогаем: S3 продолжает кормить DOUT(45). */
static void applySinkNow() {
  bool btOut = (s_sink == AudioSink::BT_A2DP);
  ampMute.hold(btOut);                    // внутренний усилитель замьючен на всё время BT_OUT
  if (btOut  && !wrlink::btoutOn()) wrlink::sendBtout(true);
  if (!btOut &&  wrlink::btoutOn()) wrlink::sendBtout(false);
}


static void applyRouteNow() {
  applySinkNow();      // ось «потребитель»
  startSource(s_source);  // ось «источник»

}

/* ---------- публичный API ---------- */

bool begin() {

  wrlink::init();    // UART к Wrover: канал нужен раньше любых маршрутов
  int s = config.store.audioSource;
  int k = config.store.audioSink;
  if (s >= 0 && s <= (int)AudioSource::BT)    s_source = (AudioSource)s;
  if (k >= 0 && k <= (int)AudioSink::BT_A2DP) s_sink   = (AudioSink)k;
  if (!srcAllowed(s_source)) s_source = AudioSource::RADIO;
  if (!sinkAllowed(s_sink))  s_sink   = AudioSink::LOCAL;

// Этап 8: после ребута BT-маршрут не автостартует (Wrover может быть
  // выключен) — предсказуемый fallback на RADIO, BT включается вручную.
 //if (s_source == AudioSource::BT) s_source = AudioSource::RADIO;
 
  if (s_source == AudioSource::BT) {
    // этап 8, шаг 3: после ребута BT не автостартует — возвращаемся не к радио
    // вслепую, а к источнику сохранённого режима плеера (играли в SD — к SD)
    s_source = (config.getMode() == PM_SDCARD) ? AudioSource::SD : AudioSource::RADIO;
    if (!srcAllowed(s_source)) s_source = AudioSource::RADIO;
  }

 // ось «потребитель»: применяем сохранённый выбор (пин mute + UART;
  // если Wrover ещё не поднялся — догонит audioroute::service())
  applySinkNow();

 // Режим плеера выравниваем с источником, но НЕ запускаем
  // воспроизведение — его сделает smartstart или первое нажатие.
  int want = (s_source == AudioSource::SD) ? PM_SDCARD : PM_WEB;
  if (config.getMode() != want) {
    if (network.status == CONNECTED) {
      config.changeMode(want);
      config.initPlaylistMode();
    } else {
      // сеть ещё не поднята (SDREADY на буте) — changeMode сейчас
      // означает ESP.restart(). Выравниваем источник под фактический режим.
      s_source = (config.getMode() == PM_SDCARD) ? AudioSource::SD : AudioSource::RADIO;
      save();
    }
  }
  
  // конфиг мог быть исправлен (недоступный источник) — синхронизируем
  if ((uint8_t)s_source != config.store.audioSource ||
      (uint8_t)s_sink   != config.store.audioSink) save();
  return true;
}

/*
bool setSource(AudioSource s) {
  if (!srcAllowed(s)) return false;
  if (s == s_source)  return true;
  stopCurrent();          // останов ДО смены маршрута — декодер не дёргается
  s_source = s;
  applyRouteNow();
  save();
  return true;
}

bool setSource(AudioSource s) {
  if (!srcAllowed(s)) return false;
  if (s == s_source)  return true;
  if (!routeValid(s, s_sink)) {
    Serial.println("[ROUTE] отказ: BT-приём и BT-выдача одновременно невозможны");
    return false;
  }
*/
bool setSource(AudioSource s) {
  if (!srcAllowed(s)) return false;
  if (s == s_source)  return true;
  if (!routeValid(s, s_sink)) {
    Serial.println("[ROUTE] отказ: BT-приём и BT-выдача одновременно невозможны");
    return false;
  }

  stopCurrent();          // останов ДО смены маршрута — декодер не дёргается
  AudioSource prev = s_source;
  s_source = s;
  if (s == AudioSource::BT) s_fallbackSrc = prev;  // Р1: куда откатываться из BT-входа

    // этап 9, шаг 4: чистка текста при любой смене источника.
  // Старый текст (имя станции/трек) не должен доживать до прихода
  // новых данных: радио пришлёт своё имя от changeMode, SD — от ID3,
  // BT — от первого META. Для BT сразу ставим нейтральную подпись.
  if (s != prev) {
    config.station.name[0] = 0;
    config.station.title[0] = 0;
    if (s == AudioSource::BT)
      strlcpy(config.station.name, "Bluetooth", sizeof(config.station.name));
    display.putRequest(NEWSTATION);
    display.putRequest(NEWTITLE);
  }


  display.putRequest(DSPSRC);

  applyRouteNow();
  save();
  return true;
}


const char* srcLabel() {
  switch (s_source) {
    case AudioSource::RADIO: return "RD";
    case AudioSource::SD:    return "SD";
    case AudioSource::BT:    return "BT";
  }
  return "?";
}

bool nextSource() {
  for (uint8_t i = 1; i <= (uint8_t)AudioSource::BT; i++) {
    AudioSource s = (AudioSource)(((uint8_t)s_source + i) % ((uint8_t)AudioSource::BT + 1));
    // в цикле пропускаем не только недоступные источники, но и запрещённые
    // текущим маршрутом: BT при активном BT_OUT невалиден — его проскакиваем
    if (srcAllowed(s) && routeValid(s, s_sink)) return setSource(s);
  }
  return false;
}
/*
bool setSink(AudioSink k) {
  if (!sinkAllowed(k)) return false;
  if (k == s_sink)     return true;
  stopCurrent();
  s_sink = k;
  applyRouteNow();
  save();
  return true;
}
*/
bool setSink(AudioSink k) {
  if (!sinkAllowed(k)) return false;
  if (k == s_sink)     return true;

  /* Р1 — вынужденный случай: BT_OUT включается (LOCAL -> BT_A2DP) при
     активном BT-входе — комбинация запрещена валидатором, тихо
     возвращаем откат-источник. Единственное место, где ось потребителя
     трогает источник: без этого ось упиралась бы в [ROUTE] отказ. */
  if (k == AudioSink::BT_A2DP && s_source == AudioSource::BT) {
    AudioSource back = srcAllowed(s_fallbackSrc) ? s_fallbackSrc : AudioSource::RADIO;
    Serial.printf("[ROUTE] BT-выход: BT-вход несовместим — возврат на %s\n",
                  back == AudioSource::SD ? "SD" : "Radio");
    setSource(back);              // s_sink ещё LOCAL — routeValid пройдёт
  }

  if (!routeValid(s_source, k)) {
    Serial.println("[ROUTE] отказ: BT-приём и BT-выдача одновременно невозможны");
    return false;
  }
  s_sink = k;
  s_tries = 0;            // новая цель — reconcile начинает заново с полного лимита

  applySinkNow();         // тихо: пин + UART, источник продолжает играть
  display.putRequest(DSPSINK);   // этап 9, шаг 4: индикатор потребителя в футере
  
  save();
  return true;
}






bool nextSink() {
  for (uint8_t i = 1; i <= (uint8_t)AudioSink::BT_A2DP; i++) {
    AudioSink k = (AudioSink)(((uint8_t)s_sink + i) % ((uint8_t)AudioSink::BT_A2DP + 1));
    if (sinkAllowed(k)) return setSink(k);
  }
  return false;
}

void applyRoute() {
  stopCurrent();
  applyRouteNow();
}

void save() {
  config.saveValue(&config.store.audioSource, (uint8_t)s_source);
  config.saveValue(&config.store.audioSink,   (uint8_t)s_sink);
}

/* SD исчезла на ходу — источник недоступен, маршрут откатывается.
   Вызывается из PR_CHECKSD ДО changeMode: без рестарта плеера,
   без рентрантности player.loop(). */
void onSourceLost() {
  if (s_source == AudioSource::SD) {
    s_source = AudioSource::RADIO;
    save();
  }
}

AudioSource source() { return s_source; }
AudioSink   sink()   { return s_sink; }

const char* sourceName() {
  switch (s_source) {
    case AudioSource::RADIO: return "Radio";
    case AudioSource::SD:    return "SD card";
    case AudioSource::BT:    return "Bluetooth";
  }
  return "?";
}

const char* sinkName() {
  switch (s_sink) {
    case AudioSink::LOCAL:   return "Speakers";
    case AudioSink::BT_A2DP: return "Bluetooth";
  }
  return "?";
}

/* Периодическая сверка с Wrover. Сценарии:
   - S3 загрузился раньше Wrover, а в конфиге BT_OUT — команда потеряна;
   - полный сброс питания: Wrover по RTC-умолчанию в SINK, конфиг ждёт BT_OUT.
   Идём к цели конфига с ограничением попыток (30 с), потом сдаёмся —
   по статистике Wrover поднимается за 3–5 с, десяти попыток с запасом. */
void service() {
  // --- reconcile BT_OUT (как было) ---
  //static uint32_t lastTry = 0;
  //static uint8_t  tries   = 0;
  bool want = (s_sink == AudioSink::BT_A2DP);
  if (wrlink::btoutOn() == want) return;   // всё честно — не дёргаем
  if (s_tries >= 10) return;                 // сдались; следующий setSink сбросит
  if (millis() - s_lastTry < 3000) return;
  s_lastTry = millis();
  s_tries++;
  Serial.printf("[ROUTE] reconcile: BTOUT -> %d (try %d)\n", want, s_tries);
  wrlink::sendBtout(want);
}



} // namespace audioroute

