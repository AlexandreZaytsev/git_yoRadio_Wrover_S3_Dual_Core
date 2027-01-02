# Индекс доков ёRadio (docs/README.md)

Правило: в корне docs/ живут только актуальные документы.
Старые версии и отработанные разборы уезжают в archive/.

Статус этапов: И13 (BT-панель в Settings) — сделано. И14 (мьют тракта) — сделано 01.01.2027. И15 (wifiout= в прошивке) — фронт готов, прошивка не начата.

## Живые доки (канон)

| Файл | Что это |
|---|---|
| yoRadio_v9_MASTER_SYNC_v1.7.md | Главный журнал срезов и этапов |
| architecture.md | Канон архитектуры проекта |
| commands.md | Канон команд (включая контракт /upload?type=wifi|bt|playlist) |
| yoRadio_v9_wifi_roles_feature_notes_v1.7.docx | Роли wifi (src/rpt) — роль пишется в csv, подключение по ▶ после И15 |
| yoRadio_v9_webui_design_summary_v1.9.docx | Актуальная дока по вебморде |
| yoRadio_v9_webui_glossary.docx | Словарь терминов вебморды (v1.1) |
| Report_on_stage_1_9_I2S_duplex_BT_v10.docx | Отчёт по этапам 1–9 (сводное, v10) |
| plan-single-to-dual.md | План перехода single -> dual |
| dual core yoRadio Wrover_S3_pinout.xlsx | Распиновка Wrover/S3 |
| v1.7_PL-01_wifi_import_playlist.md | Разбор и фикс PL-01 (контракт /upload?type=) |
| фича_мьют_01.01.2027.md | Программный мьют всего тракта (И14) |
| этап9_шаг4_адлер_план_правок_v5.md | План правок этапа 9, шаг 4 |
| ENVIRONMENT.md | Среда разработки: пути, адрес устройства, заливка вебморды |
| cmd.txt | Шпаргалка команд: pio/git, dual core |

## Открытые хвосты

- **И15** — прошивка: команда `wifiout=ssid|label||`, статус «играет: …» в wifi out
- **PL-02** — ветка /webboard в netserver.cpp решает путь по точному имени файла; закрыть параметром запроса
- **CSS** — объединить style.css и style_tokens.css в один файл
- **CSS** — вычистить дубль `#group_wifi .flex-row.last .fb` из style.css
- **README** — переписать README S3 и Wrover: только функционал и приёмы работы

## В архив (после подтверждения пользователем)

- yoRadio_v9_wifi_roles_feature_notes_v1.0–v1.5.docx
- yoRadio_v9_webui_design_summary_v1.1–v1.7.docx и yoRadio_v9_webui_design_summary.docx (без версии)
- Report_on_stage_1_8_I2S_duplex_BT_v2–v8.docx и копия v3 (1)
- диагностика_шумины_12.12.2026.md, диагностика_виды_13.12.2026.md, диагностика_тишины_12.12.2026.md
- вебморда_wifi_и_тормоз_настройка_18.12.2026.md
- v9_backup_без_разбалуки.docx
