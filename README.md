# git_yoRadio_Wrover_S3_Dual_Core

Двухчиповая интернет-радиостанция: интернет-стрим / SD-карта / Bluetooth на входе,
локальный DAC-усилитель / Bluetooth-колонка на выходе. S3 — мастер I2S и «мозг»
(вебморда, сеть, дисплей, SD), Wrover — BT-плечо (A2DP sink/source, I2S-слейв),
связь между платами — I2S + командный UART.

Продолжение проекта [git_yoRadio_Wrover_S3](https://github.com/AlexandreZaytsev/git_yoRadio_Wrover_S3)
(single core). PlatformIO-клоны Arduino-сборки
[ёРадио v0.9.693](https://github.com/e2002/yoradio/).
По идеям: [Pako2/RadioESP32](https://github.com/Pako2/RadioESP32),
[jmper-ha/jradio](https://github.com/jmper-ha/jradio).

BT-выдача использует ASRC (Asynchronous Sample Rate Converter) — приведение
частот дискретизации источников к 44,1 кГц (стандарт SBC).

## Сборка и прошивка

| Прошивка | Каталог | env | Плата | COM |
|---|---|---|---|---|
| ёрадио, основная | корень репозитория | `master_i2s_s3_pcb1` / `master_i2s_s3_pcb2` | ESP32-S3 DevKitC-1 | COM3 |
| BT-плечо: A2DP sink + I2S-слейв | `tests/04_wrover_slave_a2dp_ring` | `wrover_a2dp` | ESP32-Wrover | COM4 |
| BT-плечо, двухрежимное (sink+source) — БОЕВАЯ | `wrover-firmware` | `wrover_dual_pcb1` / `wrover_dual_pcb2` | ESP32-Wrover | COM4 |
| BT-плечо, архив теста 06 (с 05.12.2026 не собирать) | `tests/06_wrover_dual_mode` | `wrover_dual` | ESP32-Wrover | COM4 |

- С 05.12.2026 боевая Wrover-прошивка живёт в подпроекте `wrover-firmware/`
  (пути в ini — `../libs` и `../config`). Каталог теста 06 — архив.
- С 25.12.2026 — развилка платы PCB v1/v2: сборка только через env `*_pcb1`/`*_pcb2`.
  PCB v1 — дисплей ILI9341 (железо в пути, прошивка не обкатана), PCB v2 — ST7735
  (отлаженная). Вилки пинов — `#if defined(PCB_V1)/PCB_V2` в
  `config/options_master_s3.h` и `config/options_slave_wrover.h`; откат — тег
  `pcb_v2_baseline`. Подробности и команды — `docs/commands.md`, раздел 1а.

Полные команды сборки/прошивки/мониторов, протокол UART v1, git-конвейер
двух клонов, dev-цикл вебморды, жесты управления — в `docs/commands.md`.

## Логи и мониторинг

- Счётчики `[RING]` (fill/ins/skip/drop) и префиксы `[BTSRC]` — в мониторе
  **Wrover (COM4)**, не S3; «нет лога» = смотрите не в тот COM.
- Wrover пишет свои A2DP-события в свой монитор.

## Первая настройка

- Wi-Fi-сети: `data/wifi-sample.csv` — шаблон без секретов; реальный
  `data/wifi.csv` (SSID / пароль / дескриптор, до 10 сетей) в git не входит.
  Резервные копии данных — в `dev_backups/` (вне git).
- Распиновка: `docs/dual core youradio Wrover_S3-pinout.xlsx`; карта I2S-шины
  и командного UART — в `docs/architecture.md`.

## Документация

Актуальный канон — см. `docs/docs_README_index.md` (живые доки, открытые хвосты,
состав архива). Основные:

- `docs/architecture.md` — карта модулей dual-core, потоки данных, правила задач;
- `docs/commands.md` — сборка/прошивка/мониторы, протокол UART v1, жесты;
- `docs/yoRadio_v9_MASTER_SYNC_v1.7.md` — главный журнал срезов и этапов;
- `docs/Report_on_stage_1_9_I2S_duplex_BT_v10.docx` — сводный отчёт по этапам 1–9;
- `docs/фича_мьют_01.01.2027.md` — программный мьют тракта (И14);
- `docs/archive/` — отработанные версии документов (история версий — в git log).

История разработки (этапы, грабли, решения) — в MASTER_SYNC и отчётах,
не в этом файле.

## Железо прототипа

ESP32-Wrover-E N8R8 + ESP32-S3 N18R8, дисплей ST7735 (PCB v2) / ILI9341 (PCB v1),
1× энкодер + ENC2, ЦАП PCM5102A, SD-карта (SDIO), IR, USB-хаб Ugreen с внешним
питанием, внешний БП 5 В / 3 А. Питание — от внешнего БП через хаб, чтобы не было
встречных +5 В; в отладке три шнурка в один хаб (БП + два USB COM), хаб в ноут.
Макетка — две планки BB-400 на разделочной доске IKEA, фиксация держателями
для зеркал :)

<img width="768" height="1000" alt="image" src="https://github.com/user-attachments/assets/53e6ab9a-fe03-43cf-b16d-ada5649a0270" />

## Авторы

- **Серега Соколов** — вся схемотехника, выбор компонентов, софт, 3D-печать, пайка,
  логика идеи и огромная поддержка!
- **Александр Зайцев** — по-соседски: порисовать, поболтать, помоделировать,
  попрограммировать, попаять, потестить.
- **Алиса Ай** — реинжиниринг/хакинг: перелопачен исходный проект Arduino ёРадио,
  перенос на VSCode PlatformIO, все глюки и хотелки, SD в режиме SDIO — без неё
  наш проект появился бы на пару лет позже! Супер — пока бесплатна!
