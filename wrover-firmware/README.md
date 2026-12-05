# wrover-firmware — боевая прошивка Wrover (этап 9)

Выделена из теста `tests/06_wrover_dual_mode` 05.12.2026. Корень репо — боевая
прошивка S3 (ёрадио), этот подпроект — BT-плечо: ESP32-Wrover работает в двух
режимах A2DP:

- **SINK** — телефон играет в Wrover по Bluetooth, Wrover выдаёт PCM в свой
  I2S в роли слейва-TX, S3 читает линию DIN и воспроизводит через общий тракт;
- **SOURCE** — S3 ретранслирует свой поток (радио/SD) по линии DOUT → Wrover
  (I2S_NUM_1, слейв-RX) → кольцевой буфер → `BluetoothA2DPSource` → BT-колонка.

Переключение режимов — по UART от S3 (протокол v1, команда `BTOUT 0/1`).
Выбранная роль живёт в `RTC_NOINIT`-памяти (`rtcMode`) и переживает RESET —
Wrover стартует сразу в нужном режиме.

## Сборка и прошивка

Только из корня репо, `-d` обязателен (это подпроект, не корень):

```powershell
cd D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core
pio run -d wrover-firmware -t upload     # собрать + прошить Wrover (env wrover_dual, COM4)
pio device monitor -d wrover-firmware    # лог Wrover: [MODE] [RING] [SRC] [BT] — COM4
```

Полный цикл и снятие двух логов одновременно — в `docs/commands.md`, раздел 2.

## Пути в platformio.ini — важная памятка

Подпроект лежит в корне репо, поэтому относительные пути считаются от
`wrover-firmware/`:

```ini
lib_extra_dirs = ../libs   # ESP32-A2DP 1.8.12 (sha 83ea80a) — вендорена в libs/ корня
  -I../config              # общие конфиги — в config/ корня
```

НЕ заменять на `../../` (это пути глубины `tests/06_...`, из корня они вылезают
выше репо) и не убирать `../` (иначе ищется `wrover-firmware/libs`, а его нет).
Грабли проверены на практике 05.12.2026 — сборка падает на
`BluetoothA2DPSink.h: No such file or directory`.

## Памятка: BluetoothA2DPSource — только позднее создание

Глобальный объект `BluetoothA2DPSource` ломает SINK-роль (телефон не видит
устройство). Доказано бисекцией в тесте 06. Правило:

```cpp
static BluetoothA2DPSource* a2dp_source = nullptr;  // НЕ глобальный объект!
// в setup(), только в ветке SOURCE:
a2dp_source = new BluetoothA2DPSource();
```

## Известные ограничения (тюнинг, не дефекты) — из итогов теста 06

- Mifa ищется 12–16 с при входе в SOURCE — пауза «переключили, а звука нет»
  (кандидат: периодические попытки коннекта).
- `EVT MODE=SRC` приходит к S3 дважды (setup + колбэк коннекта) — идемпотентно,
  но стоит оставить одну точку.
- Мусорный байт в первом PING после бута S3 (`ERR UNKNOWN`) — кандидат:
  ретрай PING на стороне S3.
- Артефакты ASRC возможны при заиканиях сетевого потока и пересевах частоты.
- Временно: `CONFIG_LOG_MAXIMUM_LEVEL=4` (вернуть на 1 после этапа 9).

Протокол боевого тестирования шага 1 — в архивном README теста 06:
`tests/06_wrover_dual_mode/README.итоги_теста.md`.

## Статус (05.12.2026)

- Шаг 1 этапа 9 — завершён, прошивка боевая.
- Шаг 2 (маршрут BT_OUT в боевой S3: тогл IR «0», reconcile, валидация
  комбинаций) — в бою.
