# ENV — среда разработки ёRadio (алиса: зафиксировано по просьбе, 31.12)

Пути и команды окружения. Держать в шапке плана работ, не терять между диалогами.

## Пути
- Вебморда (файлы для заливки): D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core\data\www
- Мастер (основной проект, прошивка): D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core
- Слейв (BT, Wrover-прошивка): D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core\wrover-firmware

## Адрес и заливка вебморды
- Текущий адрес устройства: http://192.168.1.4
- Заливка файла (сжатие .gz по желанию — оба способа допустимы):
  curl.exe -F "script.js=@D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core\data\www\script.js" http://192.168.1.4/webboard

## Шаблоны команд (подставить имя файла)
- Вариант без сжатия:  curl.exe -F "ИМЯ=@<путь>\data\www\ИМЯ" http://192.168.1.4/webboard
- Вариант со сжатием:  залить ИМЯ.gz тем же curl (заранее перегенерировать пару, см. правила проекта)

## Напоминания по циклу правки вебморды
- Сжатые пары: если правим файл, лежащий в .gz — перегенерировать пару и заливать ОБА файла, затем Ctrl+F5.
- Через /webboard файл кладётся в /data/ или /www/ по имени (PL-02: определение пути — по точному имени файла, не по типу импорта).
