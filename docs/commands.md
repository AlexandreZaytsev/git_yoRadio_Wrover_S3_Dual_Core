# Шпаргалка команд: сборка / прошивка / монитор

Репозиторий: `D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core`
Ниже — корень репо обозначен как `%REPO%`.

Порты: **COM3 = S3** (основная плата), **COM4 = Wrover** (BT-плечо).
Порядок при включении: сначала S3 (мастер шины тянет такты), потом Wrover.
Монитор выйти: Ctrl+].

ВАЖНО (wrover-firmware): объект BluetoothA2DPSource в Wrover-прошивке не делать
глобальным — ломает SINK-роль (телефон не видит устройство). Только позднее
создание: new в SOURCE-ветке setup().

---

## 1. Основная прошивка ёрадио (S3) — корень репо

```powershell
cd D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core
pio run -t upload        # собрать + прошить S3 (env master_i2s_s3_pcb1 / master_i2s_s3_pcb2, COM3)
pio device monitor       # лог S3: [RX] [WROVER] [BT] — COM3
```

Без `-e` собирается `default_envs` = `master_i2s_s3_pcb2`. Про выбор платы —
раздел 1а. Базовый env `master_i2s_s3` напрямую не собирать (защита `#error`).

## 1а. Развилка платы PCB v1/v2 (с 25.12.2026)

Железо идёт двумя ревизиями платы, прошивки собираются только через
соответствующий env — макрос платы (`-D PCB_V1` / `-D PCB_V2`) вшивается в
сборку, правкой кода не переключается:

- **PCB v1** — дисплей ILI9341. Железо в пути, прошивка не обкатана.
- **PCB v2** — дисплей ST7735. Отлаженная конфигурация, основной вариант
  (и `default_envs` в обоих platformio.ini).

| Прошивка | env PCB v1 | env PCB v2 |
|---|---|---|
| Основная (S3) | `master_i2s_s3_pcb1` | `master_i2s_s3_pcb2` |
| Wrover-плечо | `wrover_dual_pcb1` | `wrover_dual_pcb2` |

Устройство env — одинаковое в обоих ini (корень и wrover-firmware/):

- базовый env (`master_i2s_s3` / `wrover_dual`) — без макроса платы, только
  источник для extends. Напрямую его не собирать: `options_master_s3.h` /
  `options_slave_wrover.h` выдают `#error` — защита от сборки без выбора платы;
- pcb-env — extends базового с добавлением `-D PCB_V1` / `-D PCB_V2`;
- в S3-ini pcb-env дополнительно правит build_src_filter: в pcb1
  перевключается `displays/displayILI9341.cpp` и отключается
  `displayST7735.cpp` (последний совпавший фильтр выигрывает), в pcb2 —
  наоборот. В wrover-ini макроса достаточно — Wrover дисплей не водит;
- порты COM3 (S3) и COM4 (Wrover) заданы в базовых env и наследуются pcb-env'ами.

Команды (из корня репо):

```powershell
# S3, основная прошивка
pio run -e master_i2s_s3_pcb2 -t upload   # PCB v2 (default_envs — можно и без -e)
pio run -e master_i2s_s3_pcb1 -t upload   # PCB v1

# Wrover, плечо
pio run -d wrover-firmware -t upload                    # PCB v2 (default_envs)
pio run -d wrover-firmware -e wrover_dual_pcb1 -t upload   # PCB v1
```

Вилки пинов: `#if defined(PCB_V1)` / `#if defined(PCB_V2)` в
`config/options_master_s3.h` (дисплей, I2S, SDIO, кнопки) и
`config/options_slave_wrover.h` (I2S-слейв).

Откат к состоянию до развилки — тег `pcb_v2_baseline`:

```powershell
git checkout pcb_v2_baseline -- config/
```

## 2. Wrover-прошивка — БОЕВАЯ (`wrover-firmware/`, этап 9)

```powershell
cd D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core
pio run -d wrover-firmware -t upload     # собрать + прошить Wrover
# env: wrover_dual_pcb2 (default) / wrover_dual_pcb1; базовый wrover_dual
# напрямую не собирать — #error, см. раздел 1а. COM4.

pio run -d wrover-firmware -t clean
pio run -d wrover-firmware -t upload

# ВАЖНО (06.12.2026): МОНИТОР Wrover — только из каталога подпроекта (cd, без -d).
# «pio device monitor -d wrover-firmware» из корня подсовывает монитору корневой
# ini — env и декодер не те, лог получается «не тот».
cd D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core\wrover-firmware
pio device monitor --port COM4    # лог Wrover: [MODE] [RING] [SRC] [BT] — COM4

# лог в файл:
pio device monitor --port COM4 2>&1 | Tee-Object -FilePath ..\tests\Log\firmwareWroverLogCom4.txt
```

Пути в `wrover-firmware/platformio.ini` — на уровень вверх от подпроекта:
`lib_extra_dirs = ../libs` (ESP32-A2DP 1.8.12 вендорена в `libs/`),
`-I../config` в build_flags.

Как снять два лога одновременно (Wrover + S3): VSCode-терминал один не даст,
поэтому два окна PowerShell.

Окно 1 (Wrover):

```powershell
cd D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core\wrover-firmware
pio device monitor --port COM4 2>&1 | Tee-Object -FilePath D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core\tests\Log\firmwareWroverLogCom4.txt
```

Окно 2 (S3):

```powershell
cd D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core
pio device monitor --port COM3 2>&1 | Tee-Object -FilePath D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core\tests\Log\firmwareS3LogCom3.txt
```

Останов монитора: Ctrl+C в терминале — он завершится, запись в файл вместе
с ним.

Ctrl+T Ctrl+R — сброс платы без выхода из монитора

## 3. Тест 05 — Wrover A2DP source + S3 тон (этап 9, изолированный)

```powershell
cd D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core\tests\05_wrover_a2dp_source

# Wrover (default_envs, COM4):
pio run -t upload
pio device monitor       # лог [SRC] [RING] [BT] — COM4

# S3 тон-мастер (env обязателен! COM3):
pio run -e s3_tone_master -t upload
pio device monitor -e s3_tone_master
```

Из корня: `pio run -d tests\05_wrover_a2dp_source -t upload`
и с env: `pio run -d tests\05_wrover_a2dp_source -e s3_tone_master -t upload`

## 4. Тест 04 — боевая прошивка sink-тракта (этапы 7-8)

```powershell
cd D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core\tests\04_wrover_slave_a2dp_ring
pio run -t upload        # Wrover, COM4
pio device monitor       # счётчики [RING] fill/ins/skip/drop — COM4
```

## 5. Старые тесты (01-03) — на случай отката

```powershell
cd tests\01_i2s_duplex\duplex_tone         # S3-мастер duplex-тон, COM3
cd tests\01_i2s_duplex\wrover_siren_slave  # Wrover слейв-сирена, COM4
cd tests\02_wrover_master_dac              # Wroвер мастер -> ЦАП, COM4
cd tests\03_wrover_slave_a2dp_sink         # Wrover A2DP sink напрямую, COM4
cd tests\06_wrover_dual_mode               # двухрежимный Wrover (этап 9, шаг 1) — АРХИВ
# в каждом каталоге: pio run -t upload  /  pio device monitor
```

Внимание: тест 06 с 05.12.2026 не собирать — его пути (`../../libs`, `-I../../config`)
рассчитаны на расположение внутри `tests/`, из корня они не работают.
Боевой аналог — `wrover-firmware/` (раздел 2).

---

## 6. Типовой цикл проверки (этап 9: тогл IR «0»)

1. Терминал 1: `cd wrover-firmware` → `pio device monitor --port COM4` (COM4)
2. Терминал 2: в корне репо → `pio device monitor` (COM3)
3. RESET на S3 → на COM3 ждём `[WRLINK] UART1 init (TX=17 RX=18), PING...` и `[WROVER] PONG`
4. Кнопка «0» пульта → COM3: `[IR] 0 -> BTOUT toggle`, `[WRLINK] -> BTOUT 1`, `[WROVER] OK BTOUT 1`
5. COM4: `[UART] <- BTOUT 1`, `[MODE] SINK -> SOURCE`, через пару сек `EVT MODE=SRC` (на COM3)
6. В колонке Mifa — радио. Повторное «0» — возврат в SINK.

### 6.1 Здоровая картина SOURCE (референс 12.12.2026)

- `[SRC] inRate=44010…44138` (для 48k-источника — соответственно), `step≈1.001`,
  `ins=0`, `lost=0`;
- первые ~20 с после коннекта: `fill=4095`, skip растёт — регулятор сливает излишек
  засева; потом `fill` гуляет ~600…1700, ins/skip замершие;
- `[SINK] conn state=1/0` каждые пару секунд в логе = телефон лезет подключаться,
  не влияет на измерение SOURCE (лучше выключить BT телефона на время прогона).

## 7. Протокол UART v1 (S3 <-> Wrover, 115200, строки с \n)

| Сообщение | Откуда | Смысл |
|---|---|---|
| `PING` / `PONG` | S3 -> W / W -> S3 | проверка живости канала |
| `BTOUT 1` / `BTOUT 0` | S3 -> W | включить/выключить маршрут BT_OUT |
| `OK BTOUT 1/0` | W -> S3 | принято, переключение началось |
| `ERR BTOUT BUSY` | W -> S3 | переключение уже идёт |
| `STAT` / `STAT MODE=SINK\|SRC CONN=0/1` | S3 -> W / W -> S3 | опрос состояния |
| `EVT MODE=SRC/SINK` | W -> S3 | фактическая роль сменилась (вкл. после фолбэка) |

- Замечание к протоколу UART v1: EVT MODE=SRC шлётся один раз — при буте в SOURCE
  (дубль при фактическом подключении A2DP убран 23.12.2026; для reconcile
  бут-события достаточно).
- Гонка бутов: S3 стартует раньше Wrover (~2,5 с), первые PING/STAT/BTOUT
  могут прийти с потерей байтов (`STATBTOUT 1` -> `ERR UNKNOWN`) — не дефект;
  reconcile на стороне S3 доталкивает маршрут, восстанавливать вручную не нужно.

### 7а. Протокол v1.1 — BT-скан и MAC-цель (реализация и приёмка: 19–23.12.2026)

| Сообщение | Откуда | Смысл |
|---|---|---|
| `BTSCAN=1` | S3 -> W | старт GAP-сканирования эфира (~10 с); разрешён только в SOURCE, иначе `ERR BTSCAN` |
| `OK BTSCAN` / `ERR BTSCAN` | W -> S3 | скан начат / отказ (SINK-режим или скан уже идёт) |
| `BTDEV=MAC\|имя` | W -> S3 | найденное устройство, по строке на устройство; имя может быть пустым: `BTDEV=AA:BB:CC:DD:EE:FF\|` |
| `BTSCAN DONE n` | W -> S3 | конец сканирования; n — сколько устройств передано |
| `BTMAC=xx:xx:xx:xx:xx:xx` | S3 -> W | задать MAC активной BT-цели; сохраняется в NVS Wrover (namespace `btsrc`, ключ `mac`), применяется при старте A2DP-SOURCE |
| `OK BTMAC` | W -> S3 | MAC принят и сохранён |

- Приоритет подключения в SOURCE (действует с v1.2, см. 7б): если `mac` задан
  в NVS — бут-коннект по MAC (`set_auto_reconnect(bda, 10)` до `start()`),
  после 10 попыток — нативный фолбэк библиотеки в поиск по имени.
- Дедуп результатов скана по MAC на стороне Wrover; не все устройства отдают
  имя сразу — UI показывает MAC, имя подтягивается позже или вводится вручную.
- Сканирование недоступно в SINK (Wrover сам приёмник) — guard на стороне Wrover.
- Скан поверх активного стрима проверен в бою (23.12.2026): два скана подряд
  поверх коннекта — поток не рвался, `step=1.000`.
- Сторона S3: таблица скана в RAM (до 16 устройств), списки `scanMac/scanName`,
  страховка по таймауту 15 с (если BTSCAN DONE потерялся).

### 7б. Протокол v1.2 — принудительный коннект по MAC (Б2; приёмка 23.12.2026)

| Сообщение | Откуда | Смысл |
|---|---|---|
| `BTCONN=<mac>` | S3 -> W | императивный коннект к цели по MAC; разрешён только в SOURCE, иначе `ERR BTCONN` |
| `OK BTCONN <mac>` | W -> S3 | команда принята: MAC сохранён в NVS (идемпотентно с BTMAC), идёт рестарт в SOURCE |
| `ERR BTCONN` | W -> S3 | отказ: SINK-режим или неверный формат MAC |

- Смена цели — рестартом (публичного disconnect в ESP32-A2DP 1.8.12 нет;
  горячее переключение падает в btc_av_is_connected). ACK «OK BTCONN» уходит
  ДО ESP.restart() (delay 100 мс), ретрай на S3 снимается корректно.
- На буте в SOURCE: если NVS-`mac` непуст, Wrover перед `start()` вызывает
  `set_auto_reconnect(bda, 10)` — коннект по адресу; после исчерпания попыток
  библиотека сама падает в поиск по имени (нативный фолбэк).
- В SINK `BTCONN=` даёт `ERR BTCONN`, но MAC уже сохранён предшествующим
  `BTMAC=` — при следующем входе в SOURCE коннект пойдёт к правильной цели.
- Сторона S3 (wrlink): `sendBtconn()` — отправка сразу, ретрай раз в 2 с
  до ACK (вентиль `s_statSeen`); `OK BTCONN` и `ERR BTCONN` снимают ретрай.
- Морда: кнопка ▶ у цели шлёт по ws одну команду `btconn=mac|имя||`;
  пара `BTMAC` + `BTCONN` по UART — забота прошивки S3 (она собирает её из
  bt.csv). В script.js двойной отправки нет.
- Приёмка 23.12.2026: переключение целей Лайт 2 <-> Mifa_A20 из морды,
  бут-коннект по MAC (коннект встаёт за 13–25 с), звук подтверждён на обеих
  колонках; 5 рестартов BTCONN подряд без крэшей.

## 8. Жесты управления (сведено 04.12.2026; toggle ENC2 проверен в бою)

| Жест | ENC1 | ENC2 |
|---|---|---|
| Поворот | громкость | список (радио/SD) |
| Клик | старт/стоп | старт/стоп |
| Двойной клик | цикл источников: RADIO → SD → BT; при активном BT_OUT BT проскакивается (RADIO → SD → RADIO) | **toggle LOCAL ↔ BT_OUT** (дубль IR «0») |
| Долгое нажатие | режим списка | режим громкости |

- В режимах (список, громкость) оба энкодера дублируют друг друга: если оба в
  одном режиме — крутят одно и то же.
- Пульт «0» — toggle потребителя (дубль жеста 2.3).
- Чистые оси Р1 (06.12.2026): тогл BT_OUT НЕ трогает источник. Единственный
  вынужденный случай: включение BT_OUT при активном BT-входе — источник тихо
  возвращается на прежний (откат), иначе ось упирается в `[ROUTE] отказ`.
- Вебморда (02.01.2027): И8 готово (шапка, бейджи, тапы); tune-страница
  routesfrm.html работает (якоря, табы source/sink, BT- и wifi-панели);
  wifi out — фронт готов, прошивка ждёт И15 (см. §15).
- Соглашение по жестам: короткие жесты — частые операции (зеркалятся на обоих
  энкодерах), двойной клик — переключение оси маршрутизатора (ENC1 — ось
  источников, ENC2 — ось потребителя), долгое нажатие — режимы.
- Закладка: если потребителей станет больше двух (SPDIF, второй приёмник),
  жест 2.3 превратится в цикл по оси или откроет страницу маршрутов.

---

## 9. Dev-цикл вебморды (загрузка файлов без перепрошивки)

Файлы заливаются POST'ом на `/webboard`; обработчик пишет их в `/www/`
(исключения — `wifi.csv` и `playlist.csv`, они в `/data/`).
Боевой адрес устройства: `http://192.168.1.4`.

```powershell
# HTML / JS / CSS — на /webboard, поле "file" или "<имя>=@":
curl.exe -F "options.html=@%REPO%\data\www\options.html" http://192.168.1.4/webboard
curl.exe -F "routesfrm.html=@%REPO%\data\www\routesfrm.html" http://192.168.1.4/webboard
curl.exe -F "script.js=@%REPO%\data\www\script.js" http://192.168.1.4/webboard
curl.exe -F "style.css=@%REPO%\data\www\style.css" http://192.168.1.4/webboard
curl.exe -F "style_tokens.css=@%REPO%\data\www\style_tokens.css" http://192.168.1.4/webboard

# можно несколько файлов разом:
curl.exe -F "file=@a.html" -F "file=@b.js" http://192.168.1.4/webboard

# CSV: wifi.csv и playlist.csv — поля "wifile"/"plfile" на /upload с ?type=:
curl.exe -F "wifile=@%REPO%\data\wifi.csv" "http://192.168.1.4/upload?type=wifi"
curl.exe -F "plfile=@%REPO%\data\playlist.csv" "http://192.168.1.4/upload?type=playlist"

# bt.csv — поле "btfile" на /upload с ?type=bt:
curl.exe -F "btfile=@%REPO%\data\bt.csv" "http://192.168.1.4/upload?type=bt"
```

- обязательно `curl.exe` — голый `curl` в PowerShell это псевдоним
  `Invoke-WebRequest`, с `-F` он не справится;
- **контракт PL-01 (обязателен):** назначение загрузки сервер определяет по
  точному имени поля (`wifile`/`btfile`/`plfile`) И типу в query
  (`/upload?type=wifi|bt|playlist`). Без `?type=` файл bt.csv попадает
  в `/data/` — так «не работает»; путь всегда с `?type=` (урок PL-01,
  полный разбор — docs/v1.7_PL-01_wifi_import_playlist.md);
- во время загрузки обработчик шлёт `PR_STOP` — плеер на секунду затихает, это норма;
- проверка доставки: `http://IP/test.txt` — несжатый файл отдаётся напрямую
  (plain-first), проверено 03.12.2026;
- удаление файлов webboard не поддерживает; полная очистка — `?clearspiffs`
  (стирает и wifi.csv/playlist.csv — осторожно).

## 10. Типовой цикл проверки: этап 9, шаг 2 (выполнен 03.12.2026, 7/7)

1. Чистый бут → LOCAL, усилитель открыт, Wrover в SINK.
2. IR «0» → `[UART] <- BTOUT 1` (COM4), `[MODE] SINK -> SOURCE`, ~5–8 с → `conn=1`,
   Mifa играет, усилитель замьючен.
3. Пауза (клик энкодера) в BT_OUT: колонка молчит; COM4 — `ins` замерли,
   `fill` 600–2100 (кольцо живо).
4. IR «0» обратно → `[MODE] SOURCE -> SINK`, размьют усилителя.
5. Двойной клик (BT-источник) при BT_OUT → COM3: `[ROUTE] отказ: BT-приём и
   BT-выдача одновременно невозможны`, ничего не переключилось.
6. Reset Wrover вручную → COM3 `[WROVER] STAT MODE=SINK` → доталкивание ~70 мс.
7. Двойной reset обеих плат → COM3 `applySinkNow` в begin() сразу шлёт BTOUT 1,
   плюс `[ROUTE] reconcile: BTOUT -> 1 (try 1)`; звук в Mifa через ~21 с.

## 10а. Итоговая валидация шага 2 (06.12.2026, чистые оси Р1) — 5/5

1. Радио играет → IR «0» → радио идёт в Mifa, источник не дёргается (ноль `[ROUTE] отказ`).
2. IR «0» обратно → радио вернулось в динамики.
3. ENC1 dbl при BT_OUT: Radio → SD → Radio (BT проскакивается), «клетки» нет.
4. Звуковой цикл закрыт: после возврата в SINK телефон дозвонился ~1,05 с, стрим шёл в общий тракт.
5. 7 тоглов за сессию — ни одного крэша; reconcile — с первой попытки.

## 10б. Приёмка Б2: смена BT-цели из морды (23.12.2026) — пройдена

1. Бут в SOURCE с непустым NVS-`mac`: лог `[BT] boot connect by MAC ...`,
   родная строка библиотеки `==> a2dp connecting to: ...`.
2. ▶ по цели в морде → ws `btconn=mac|имя||` → S3 шлёт `BTMAC` + `BTCONN` →
   оба ACK → рестарт в SOURCE → коннект к новой цели по MAC (13–25 с) →
   `conn=1`, звук.
3. Цели: Яндекс Лайт 2 (ec:34:e2:92:f7:93), Mifa_A20 (f4:4e:fd:9c:e0:bc) —
   звук подтверждён на обеих; цели хранятся в `bt.csv` (3 записи).
4. Скан эфира поверх активного коннекта — поток не рвётся.
5. Статусы «подключаю/играет/не подключился» — закрыто 02.01.2027
   (функция `btConnState` в script.js; хвост «надпись не снимается» устарел).
6. Громкость BT-цели отдельная: после коннекта Алиса-колонка может стартовать
   с нулевой громкостью Bluetooth («Алиса, громкость максимальная»).

---

## 11. Git-конвейер (два клона: дом и работа)

Выполнять из корня репозитория:

```powershell
git add <файлы>          # staging; пути — от корня, не от подкаталога
git commit -m "..."      # коммит
git push origin main     # выложить
```

Конвейер: перед началом работы — `git pull`; перед уходом — коммит и `git push`;
изменения «не видятся»? проверить `git status` из корня.

Разрешение конфликтов при pull:

```powershell
git pull --rebase origin main        # свои коммиты поверх удалённых (обычно лучший вариант)
git config --global pull.rebase true # rebase стратегией по умолчанию — обычный pull из VS Code работает сам
git reset --hard origin/main         # локальные коммиты не нужны, GitHub — истина (осторожно: сотрёт их)
```

Архив для релиза (PowerShell, одна строка):

```powershell
git archive --format=zip --output=<путь>\yoRadio.vs-v1.0.0.zip --prefix=yoRadio.vs-v1.0.0/ v1.0.0 ':(exclude)hardware' ':(exclude)data_original'
```

## 12. Диагностика паник и «поздних» падений

Монитор с декодером паник: `pio device monitor --filter esp32_exception_decoder`
Тест этапа 9, шаг 3 (маршруты): SD играет → «радио × LOCAL» → пауза 15 с → «SD × BT_OUT» → пауза 15 с → 2–3 цикла; потом 3–5 мин покоя с открытой страницей (ловля «поздних» паник). MP3 error -2/-6/-9 в момент переключений — норма декодера.

---

## 13. Дисплей: конфиги этапа 9, шаг 4

- ST7735 (прототип): `displayST7735conf_custom.h` — полосы станции (две линии,
  нижняя на y20), бейдж источника (`srcbgConf`+`srcbadgeConf`), погода (П7,
  ширина 128), прогресс П1–П9 закрыт 12.12.2026.
- ILI9341 (БОЕВОЙ): конфиги бейджа (srcbgConf/srcbadgeConf/btsinkConf/
  apmetaBGConf, SRCBADGE_W/SRCBADGE_LEFT) в конфиге — сборка ОК (12.12.2026).
  `metaConf` сузить до `MAX_WIDTH-SRCBADGE_W`. Боевой прогон чек-листа
  (задел v5, п.4) — после подключения дисплея; затем тег `stage9-step4-end`.

---

## 14. Версии протокола UART (S3 <-> Wrover)

| Версия | Дата | Что добавлено |
|---|---|---|
| v1 | 04.12.2026 | PING/PONG, BTOUT 1/0, STAT, EVT MODE |
| v1.1 | 19.12.2026 | BTSCAN=1, BTDEV, BTSCAN DONE, BTMAC; META TITLE/ARTIST, BTNAME (шаг 4) |
| v1.2 | 23.12.2026 | BTCONN=<mac> — принудительный коннект по MAC (Б2); MAC в NVS применяется на буте |

## 15. Команды вебморды (ws) — полный справочник

Канал: WebSocket, команды отправляет script.js, обрабатывает прошивка S3.
Ответы на команды — json-объекты тем же каналом; события (btitem, conn, ...)
шлются по инициативе сервера.

### 15.1 Маршрутизация

| Команда | Смысл | Ответ/события |
|---|---|---|
| `setsource=<n>` | сменить источник (0=RADIO, 1=SD, 2=BT) | статусы через бейджи (getindex) |
| `setsink=<n>` | сменить потребителя (0=LOCAL, 1=BT_OUT, 2=WIFI_OUT) | статусы через бейджи (getindex) |
| `wifiout=ssid\|лейбл\|\|` | подключить wifi-цель (repeater); зеркально `btconn=` | **И15 — прошивка пока игнорирует**; фронт шлёт сразу, статус «подключаю: …» |

### 15.2 Состояние (poll при открытии страниц)

| Команда | Смысл | Ответ |
|---|---|---|
| `getindex` | первичный снимок состояния плеера | json (источник, потребитель, громкость, метаданные, mute) |
| `getsystem` | системная информация | json |
| `getscreen` | состояние экрана | json |
| `gettimezone` | часовой пояс | json |
| `getweather` | погода | json |
| `getcontrols` | настройки управления/энкодеров | json |
| `getactive` | активная страница/режим морды | json |

### 15.3 BT-панель (Settings, tune)

| Команда | Смысл | Ответ/события |
|---|---|---|
| `btscan` | запустить скан эфира (S3 ставит потребителя в BT_OUT на время скана, пауза 4 с, потом BTSCAN) | `btscanlist` — найденные устройства |
| `getbtlist` | запрос сохранённого bt.csv | поток `btitem` (по строке), конец — `btend` |
| `getbtscan` | запрос текущего скана (для доживания страницы) | поток `btscanlist`/`btend` |
| `btconn=mac\|имя\|\|` | подключить BT-цель по MAC | S3 шлёт `BTMAC`+`BTCONN` по UART (§7б); события `conn` ведут статусы («подключаю/играет/не подключился», btConnState) |
| Сохранение списка | Save/Import bt.csv | POST `/upload?type=bt` (§9), без ребута |

### 15.4 Настройки и режимы

| Команда | Смысл | Ответ |
|---|---|---|
| `setts=OPEN` / `setts=CLOSE` | страница настроек открыта/закрыта (S3 держит паузу и приглушение) | json |
| `newmode=<n>` | смена режима (страница) | json |
| `reboot` / `format` / `reset` | ребут / формат SPIFFS / сброс настроек | json |
| `reset=<имя>` | сброс отдельной настройки | json |
| `mdnsname=<имя>` | сменить mDNS-имя | json |
| `rebootmdns` | перезапуск mDNS | json |
| `bass=<n>` / `middle=<n>` / `trebble=<n>` | тембры | json |
| `volume=<n>` | громкость | json |
| `mute=1/0` | **И14** программный мьют всего тракта (вебформа + кнопка плеера); отдельно существует давний аппаратный мьют на пин усилителя — не путать | `{"mute":0/1}` всем клиентам; статус входит в первичный GETINDEX |
| `wifireboot` | перезапуск wifi-модуля | json (проверить) |

- Детали мьюта — docs/фича_мьют_01.01.2027.md.
- Пометку «(проверить)» снять после сверки с обработчиками netserver.cpp:
  где прошивка реально ветвится, а где команда — заглушка.
