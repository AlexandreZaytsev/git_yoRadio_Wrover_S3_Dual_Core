# ENV — среда разработки ёRadio (обновлено 02.01.2027)

Пути и команды окружения. Держать в шапке плана работ, не терять между диалогами.

## Пути
- Вебморда (файлы для заливки): D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core\data\www
- Мастер (основной проект, прошивка S3): D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core
- Слейв (BT, Wrover-прошивка): D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core\wrover-firmware

## Адрес устройства
- Боевой: http://192.168.1.4

## Заливка вебморды — только несжатые файлы

Ключевая находка (31.12): сервер отдаёт несжатый options.html (26 257 байт) и на
Accept-Encoding: gzip не реагирует вообще — ни Content-Encoding, ни отдачи
gz-версии. ETag равен размеру файла, то есть кэш привязан к размеру, и Ctrl+F5
после заливки точно пробивает старую копию.

Вывод: прошивка раздаёт файлы напрямую с диска, gz-пары не нужны — заливаем
несжатые файлы, пары не генерируем. (Тема gz закрыта; style_tokens.css.gz
удалён из SPIFFS 02.01.)

Актуальный состав файлов: options.html, routesfrm.html, script.js, style.css,
style_tokens.css. routes.html и routes.js из SPIFFS удалены (02.01) — не заливать.

    curl.exe -v -F "options.html=@D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core\data\www\options.html" http://192.168.1.4/webboard
    curl.exe -v -F "script.js=@D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core\data\www\script.js" http://192.168.1.4/webboard
    curl.exe -v -F "style.css=@D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core\data\www\style.css" http://192.168.1.4/webboard
    curl.exe -v -F "style_tokens.css=@D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core\data\www\style_tokens.css" http://192.168.1.4/webboard

- обязательно curl.exe — голый curl в PowerShell это Invoke-WebRequest, с -F он не справится;
- во время загрузки обработчик шлёт PR_STOP — плеер на секунду затихает, это норма;
- проверка доставки: http://IP/test.txt — несжатый файл отдаётся напрямую (plain-first), проверено 03.12.2026;
- после заливки Ctrl+F5.

## CSV (wifi.csv / bt.csv / playlist.csv) — только /upload с ?type=

Контракт PL-01: назначение загрузки сервер определяет по точному имени поля
(wifile / btfile / plfile) И типу в query. Без ?type= файл попадает в /data/ —
так «не работает» (полный разбор — docs/v1.7_PL-01_wifi_import_playlist.md).

    curl.exe -F "wifile=@D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core\data\wifi.csv" "http://192.168.1.4/upload?type=wifi"
    curl.exe -F "btfile=@D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core\data\bt.csv" "http://192.168.1.4/upload?type=bt"
    curl.exe -F "plfile=@D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core\data\playlist.csv" "http://192.168.1.4/upload?type=playlist"

Save bt.csv из морды (BT-панель в Settings) — тот же /upload?type=bt, без ребута.

## Напоминания
- PL-02 (открытый хвост): путь кладки через /webboard определяется по точному имени файла, не по типу импорта.
- Удаление файлов /webboard не поддерживает; полная очистка — ?clearspiffs
  (стирает и wifi.csv / playlist.csv — осторожно).
