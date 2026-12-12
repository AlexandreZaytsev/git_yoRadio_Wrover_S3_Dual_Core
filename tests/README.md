# Тесты проекта (tests/)

## Каталоги

01_i2s_duplex
 - duplex_tone            — S3-мастер I2S, тактирует Wrover, реле RX→TX + статистика
 - wrover_siren_slave     — Wrover гонит I2S-сирену на S3, тот на ЦАП

02_wrover_master_dac      — Wrover гонит сирену напрямую на ЦАП (план Б, не победил)

03_wrover_slave_a2dp_sink — в паре с duplex_tone: принимает Bluetooth и гонит его
                            в S3 по I2S, тактируемый S3

04_wrover_slave_a2dp_ring — этапы 7–8: телефон → Wrover A2DP sink → кольцевой буфер
                            с адаптацией тактов → I2S слейв-TX → S3.
                            База этапов 7–8; боевая прошивка выделена в wrover-firmware/

05_wrover_a2dp_source     — этап 9 (начало): S3-мастер шлёт тон 1000 Гц в DOUT(45),
                            Wrover читает его на I2S_NUM_1 (слейв-RX) и стримит
                            в BT-колонку Mifa_A20 как A2DP source.
                            Новых проводов нет, роли тактов не меняются (мастер — S3)

06_wrover_dual_mode       — этап 9 (шаг 1), АРХИВ с 05.12.2026 (не собирать из корня:
                            пути ../../ рассчитаны на tests/). Совмещает тесты 04 и 05:
 - SINK (по умолчанию): телефон → A2DP sink → кольцо с адаптацией → I2S_NUM_0
   слейв-TX → S3 DIN(47)
 - SOURCE (маршрут BT_OUT): S3 DOUT(45) → I2S_NUM_1 слейв-RX → кольцо → ASRC →
   A2DP source → колонка Mifa_A20
 Переключение по UART от S3, протокол v1: PING/PONG, BTOUT 1/0, STAT, EVT MODE=SRC/SINK.
 Переключение всегда рестартом (горячее крешит BT-стек), роль живёт в RTC_NOINIT.
 Оба I2S-драйвера ставятся один раз, задачи живут всегда, гейтятся флагом режима.
 ASRC (SOURCE): дробный шаг чтения с линейной интерполяцией, засев по притоку
 до коннекта, регулятор уровня к цели 2048, обрезка кольца после коннекта.
 Синхронизация флага на S3 (wrlink): зеркалирование EVT + STAT-опрос раз в 2 с.
 В SOURCE-режиме тракт S3 (I2S_NUM_0) продолжает кормить тишиной — шина не глохнет.

 БОЕВАЯ двухрежимная прошивка Wrover живёт в wrover-firmware/ (см. README корня
 и commands.md, раздел 2). Правки 12.12.2026 (writerTask на core 1, RX-DMA 32×256)
 в архив НЕ перенесены — здесь всё как было на шаге 1.

## Дерево

tests/
├── 01_i2s_duplex/
│   ├── duplex_tone/            ← S3-мастер: реле RX→TX + статистика
│   └── wrover_siren_slave/     ← Wrover-слейв + сирена (исторический, оставить)
├── 02_wrover_master_dac/       ← план Б (Wrover-мастер), не победил
├── 03_wrover_slave_a2dp_sink/  ← этап 6: A2DP напрямую в слейв-TX
├── 04_wrover_slave_a2dp_ring/  ← этапы 7–8: A2DP + кольцевой буфер с подстройкой
├── 05_wrover_a2dp_source/      ← этап 9: Wrover как A2DP source
│   ├── src/main_s3_tone.cpp        ← env s3_tone_master: тон 1000 Гц (COM3)
│   └── src/main_wrover_source.cpp  ← env wrover_a2dp_source: слейв-RX → BT (COM4)
└── 06_wrover_dual_mode/        ← этап 9, шаг 1: SINK/SOURCE, UART — АРХИВ

## Сводная таблица

| Тест | Этап | Чип/роль | Что проверяет | Статус |
|------|------|----------|---------------|--------|
| 01_i2s_duplex/duplex_tone | 1, 3, 5 | S3 master | full-duplex, реле+статистика | ✔ боевой |
| 01_i2s_duplex/wrover_siren_slave | 4 | Wrover slave | слейв-TX, сирена | исторический |
| 02_wrover_master_dac | план Б | Wrover master | Wrover-мастер → ЦАП | заархивирован |
| 03_wrover_slave_a2dp_sink | 6 | Wrover slave-TX | A2DP → слейв-TX напрямую | ✔ подтверждён |
| 04_wrover_slave_a2dp_ring | 7–8 | Wrover slave-TX | A2DP + кольцевой буфер с подстройкой | база этапов 7–8 (боевая — wrover-firmware/) |
| 05_wrover_a2dp_source | 9 | Wrover slave-RX | I2S RX → A2DP source → BT-колонка | ✔ подтверждён |
| 06_wrover_dual_mode | 9 (шаг 1) | Wrover slave TX+RX | SINK/SOURCE по UART, ASRC, STAT | АРХИВ с 05.12.2026 |
| wrover-firmware/ (вне tests/) | 9 | Wrover dual | боевая двухрежимная прошивка BT-плеча | ✔ боевой |

## Референс здорового SOURCE-прогона (12.12.2026, COM4)

```
[SRC] fill=0, ins=0 skip=0 lost=0, conn=0, inRate=44138, step=1.088   ← до коннекта
[SRC] fill=4095, ins=0 skip=N... lost=0, conn=1, inRate=44138, step=1.001 ← сразу после коннекта
[SRC] fill=641..1700, ins=0 skip=..., lost=0, conn=1, inRate=44010..44138, step=1.000..1.001
```

- inRate стационарно 44010–44138 — приток живой. Уход inRate вниз (тысячи/десятки
  тысяч «кадров») — роняет шину: в первую очередь смотри контакт на макетке.
- skip после коннекта скачет (слив засева к цели 2048) — норма; через 20–30 с
  ins/skip замершие — стационар.
- fill гуляет 600–1700 вокруг цели — нормальная рябь ASRC.
- `[SINK] conn state=1/0` каждые 1–3 с до включения BTOUT — телефон пытается
  подключаться; на измерение не влияет, но для чистого лога BT телефона лучше выключать.
