/* ============================================================
   audioroute.h — маршрутизатор аудиоисточников (этап 7–8)

   Единственная точка, где решается «что сейчас играет»:
     RADIO  — интернет-радио;
     SD     — файлы с SD-карты;
     BT     — поток A2DP от Wrover (модуль btsource).

   Ответственность:
     - хранит текущий источник (enum AudioSource);
     - setSource(): корректный stop текущего -> begin нового;
     - begin(): при загрузке выбирает источник по сохранённому
       режиму (фолбэк после ресета — smartstart);
     - источник BT при активном приёме сам ведёт smartstart
       (1 = играет, 0 = пауза/стоп) — автостарт после ребута.

   Правило: UI и обработчики команд не встраивают логику
   переключения сами — только зовут setSource() / API источника.
   ============================================================ */
/* ============================================================
   audioroute.h — маршрутизатор аудио: источник x потребитель

   Две независимые оси маршрута (активна ровно одна пара):
     источник:  RADIO -> SD -> BT
     потребитель: LOCAL -> BT_A2DP

   Заглушки BT честно отклоняются в single core (srcAllowed /
   sinkAllowed) и заработают в dual core без правок меню.

   Замечание для dual core: BT-источник (Wrover = A2DP sink,
   поток приходит по I2S) и BT-потребитель (Wrover = A2DP
   source, выдача в колонку) — два РАЗНЫХ режима работы Wrover,
   одновременно они недопустимы. Валидацию комбинаций добавить
   в setSource()/setSink() на этапе dual core.
   ============================================================ */
#ifndef AUDIOROUTE_H
#define AUDIOROUTE_H

#include <Arduino.h>

namespace audioroute {

enum class AudioSource : uint8_t { RADIO = 0, SD, BT };
enum class AudioSink   : uint8_t { LOCAL  = 0, BT_A2DP };

/* Инициализация: восстановить маршрут из конфига (TODO(1)),
   применить его к плееру. Вызывать после загрузки конфига. */
bool begin();

/* --- ось «источник» --- */
bool setSource(AudioSource s);  // false = источник недоступен
bool nextSource();              // циклически по доступным
AudioSource source();
const char* sourceName();       // "Radio" / "SD card" / "Bluetooth"

/* --- ось «потребитель» --- */
bool setSink(AudioSink k);
bool nextSink();
AudioSink sink();
const char* sinkName();         // "Speakers" / "Bluetooth"

/* Единая точка последовательности: stop -> смена маршрута ->
   запуск нового. Вызывать из пунктов меню ПОСЛЕ setSource /
   setSink (или вместо пары «останов+запуск» в своём коде). */
void applyRoute();

/* Сохранить текущий маршрут в конфиг (TODO(1)). */
void save();

/* SD исчезла на ходу: откат источника на RADIO + сохранение.
   Вызывать ДО config.changeMode(PM_WEB) — имена функций не вызываем. */
void onSourceLost();

} // namespace audioroute

#endif // AUDIOROUTE_H
