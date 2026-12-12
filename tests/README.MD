тесты

01_i2s_duplex
 - duplex_tone - s3 мастер i2s тактирует wrover
 - wrover_siren_slave - wrover гонит i2s сирену на S3 а он на dac

02_wrover_master_dac - wrover гонит i2s сирену напрямую на цап - сирена стерео из уха в ухо на концах крякалка

03_wrover_a2dp_sink - в паре с duplex_tone - принимает блютуз и гонит его в s3 по i2s тактируемый s3

04_wrover_slave_a2dp_ring - этап 7-8: телефон -> wrover A2DP sink -> кольцевой буфер с адаптацией тактов -> I2S слейв-TX -> s3. Боевая прошивка BT-плеча

05_wrover_a2dp_source - этап 9 (начало): s3 мастер шлёт тон 1000 Гц в DOUT(45), джампер уже идёт на wrover DIN(22); wrover читает его I2S_NUM_1 (слейв-RX) и стримит в BT-колонку Mifa_A20 как A2DP source (BluetoothA2DPSource из libs/ESP32-A2DP). Новых проводов нет, роли тактов не меняются (мастер - s3, обе стороны)

06_wrover_dual_mode - этап 9 (шаг 1), БОЕВОЙ: совмещает тесты 04 и 05 в одной прошивке. Два режима Wrover, активен ровно один:
 - SINK (по умолчанию, как тест 04): телефон -> A2DP sink -> кольцо с адаптацией -> I2S_NUM_0 слейв-TX -> S3 DIN(47)
 - SOURCE (маршрут BT_OUT, как тест 05): S3 DOUT(45) -> I2S_NUM_1 слейв-RX -> кольцо -> ASRC -> A2DP source -> колонка Mifa_A20
 Переключение по UART от S3, протокол v1: PING/PONG, BTOUT 1/0, STAT, EVT MODE=SRC/SINK.
 Горячее переключение крешит BT-стек (btc_av_is_connected) — переключение всегда рестартом:
 роль в RTC_NOINIT-памяти переживает ESP.restart(), подача питания сбрасывает в SINK.
 Оба I2S-драйвера ставятся один раз, задачи живут всегда, гейтятся флагом режима.
 ASRC (SOURCE): приток станции 44,1/48 кГц, BT-стек шлёт 44,1 кГц — дробный шаг чтения
 с линейной интерполяцией; засев по притоку до коннекта (кольцо до коннекта не копится),
 регулятор уровня кольца к цели 2048, мгновенный пересев при смене частоты (2 окна >2%);
 после зазора коннекта (~5 с, молчание Mifa — норма) кольцо обрезается до хвоста (~46 мс)
 одним прыжком — старт без дрели, стационар ins/skip замершие.
 Синхронизация флага на S3 (wrlink): зеркалирование EVT + STAT-опрос раз в 2 с до
 первого сообщения Wrover — флаг честный при любом порядке включения плат.
 В SOURCE-режиме тракт в S3 (I2S_NUM_0) продолжает кормить тишиной - шина не глохнет.

tests/
├── 01_i2s_duplex/
│   ├── duplex_tone/            ← S3-мастер: реле RX→TX + статистика (боевой сейчас)
│   └── wrover_siren_slave/     ← старый: Wrover-слейв + сирена (этап отладки, оставить)
├── 02_wrover_master_dac/       ← план Б (Wrover-мастер), эксперимент, не победивший
├── 03_wrover_slave_a2dp_sink/  ← Этап 6: A2DP напрямую в слейв-TX (проверено, в репо)
├── 04_wrover_slave_a2dp_ring/  ← Этап 7-8: A2DP + кольцевой буфер с подстройкой
│   ├── src/main.cpp
│   └── platformio.ini
├── 05_wrover_a2dp_source/      ← Этап 9: Wrover как A2DP source
│   ├── platformio.ini
│   └── src/
│       ├── main_s3_tone.cpp        ← env s3_tone_master: S3 мастер, тон 1000 Гц (COM3)
│       └── main_wrover_source.cpp  ← env wrover_a2dp_source: слейв-RX → BT-колонка (COM4)
└── 06_wrover_dual_mode/        ← Этап 9, шаг 1: SINK/SOURCE в одной прошивке, UART
    ├── platformio.ini
    └── src/
        └── main.cpp                ← env wrover_dual: два режима, протокол v1, фолбэк RTC+рестарт

| Тест | Этап | Чип/роль | Что проверяет | Статус |
|------|------|----------|---------------|--------|
| 01_i2s_duplex/s3_master_duplex_tone | 1, 3, 5 | S3 master | full-duplex, реле+статистика | ✔ боевой |
| 01_i2s_duplex/wrover_slave_siren | 4 | Wrover slave | слейв-TX, сирена | исторический |
| 02_wrover_master_dac | план Б | Wrover master | Wrover-мастер → ЦАП | заархивирован |
| 03_wrover_slave_a2dp_sink | 6 | Wrover slave-TX | A2DP → слейв-TX напрямую | ✔ подтверждён |
| 04_wrover_slave_a2dp_ring | 7-8 | Wrover slave-TX | A2DP + кольцевой буфер с подстройкой | ✔ боевой (BT-плечо) |
| 05_wrover_a2dp_source | 9 | Wrover slave-RX | I2S RX → A2DP source → BT-колонка (Mifa_A20) | ✔ подтверждён |
| 06_wrover_dual_mode | 9 (шаг 1) | Wrover slave TX+RX | SINK/SOURCE по UART, рестарт-переключение, ASRC, STAT-синхронизация | ✔ боевой (BT-плечо) |
