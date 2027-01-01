# Индекс доков ёRadio (docs/README.md)

Правило: в корне docs/ живут только актуальные документы. Старые версии и отработанные разборы уезжают в archive/.

## Живые доки (канон)

| Файл | Что это |
|---|---|
| architecture.md | Канон архитектуры проекта |
| commands.md | Канон команд (включая контракт /upload?type=wifi\|bt\|playlist) |
| yoRadio_v9_wifi_roles_feature_notes_v1.6.docx | Актуальная дока по wifi-ролям |
| yoRadio_v9_webui_design_summary_v1.4.docx | Актуальная дока по вебморде |
| yoRadio_v9_glossary.docx | Глоссарий |
| Report_on_stage_1_8_I2S_duplex_BT_v9.docx | Актуальный отчёт по этапам 1–8 |
| plan-single-to-dual.md | План перехода single -> dual |
| dual core yoRadio Wrover_S3_pinout.xlsx | Распиновка Wrover/S3 |
| v1.7_PL-01_wifi_import_playlist.md | Разбор и фикс PL-01 (контракт /upload?type=) |
| фича_мьют_01.01.2027.md | Программный мьют всего тракта (И14), 01.01.2027 |
| ENVIRONMENT.md | Среда разработки: пути, адрес устройства, заливка вебморды curl'ом |
| cmd.txt | Личная шпаргалка команд: pio/git, dual core, скрипт сжатия для Э1 |


## Открытые хвосты (следующие работы)

- **PL-02** — ветка /webboard в netserver.cpp решает путь /www/ или /data/ по точному имени файла. Закрыть тем же способом: параметр запроса вместо анализа имени.

## В архив (после подтверждения пользователем)

- все старые версии: yoRadio_v9_wifi_roles_feature_notes_v1.0–v1.5.docx
- yoRadio_v9_webui_design_summary_v1.1–v1.3.docx и yoRadio_v9_webui_design_summary.docx (без версии)
- Report_on_stage_1_8_I2S_duplex_BT_v2–v8.docx и копия v3 (1)
- диагностика_шумины_12.12.2026.md, диагностика_виды_13.12.2026.md (разборы завершены)
- вебморда_wifi_и_тормоз_настройка_18.12.2026.md (отработанная настройка)
- v9_backup_без_разбалуки.docx (backup-документ)
- cmd.txt (уточнить назначение перед удалением)

## Что показывать на сессии про BT-блок

1. commands.md — контракт /upload?type= (bt зарезервирован)
2. architecture.md — место BT в маршрутах аудио
3. Report_on_stage_1_8_I2S_duplex_BT_v9.docx — текущее состояние этапа
4. v1.7_PL-01_wifi_import_playlist.md — свежий контракт импорта
