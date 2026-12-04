# Шпаргалка команд: сборка / прошивка / монитор

Репозиторий: `D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core`
Ниже — корень репо обозначен как `%REPO%`.

Порты: **COM3 = S3** (основная плата), **COM4 = Wrover** (BT-плечо).
Порядок при включении: сначала S3 (мастер шины тянет такты), потом Wrover.
Монитор выйти: Ctrl+].

---

## 1. Основная прошивка ёрадио (S3) — корень репо

```powershell
cd D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core
pio run -t upload        # собрать + прошить S3 (env master_i2s_s3, COM3)
pio device monitor       # лог S3: [RX] [WROVER] [BT] — COM3
```

## 2. Тест 06 — Wrover два режима SINK/SOURCE (этап 9, шаг 1)

```powershell
cd D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core\tests\06_wrover_dual_mode
pio run -t upload        # собрать + прошить Wrover (env wrover_dual, COM4)
pio device monitor       # лог Wrover: [MODE] [RING] [SRC] [BT] — COM4
```

Одним заходом из корня, без cd:

```powershell
pio run -d tests\06_wrover_dual_mode -t upload
pio device monitor -d tests\06_wrover_dual_mode
```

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
cd tests\02_wrover_master_dac              # Wrover мастер -> ЦАП, COM4
cd tests\03_wrover_slave_a2dp_sink         # Wrover A2DP sink напрямую, COM4
# в каждом каталоге: pio run -t upload  /  pio device monitor
```

---

## Типовой цикл проверки (этап 9)

1. Терминал 1: `cd ...\tests\06_wrover_dual_mode` → `pio device monitor` (COM4)
2. Терминал 2: в корне репо → `pio device monitor` (COM3)
3. RESET на S3 → на COM3 ждём `[WRLINK] UART1 init (TX=17 RX=18), PING...` и `[WROVER] PONG`
4. Кнопка «0» пульта → COM3: `[IR] 0 -> BTOUT toggle`, `[WRLINK] -> BTOUT 1`, `[WROVER] OK BTOUT 1`
5. COM4: `[UART] <- BTOUT 1`, `[MODE] SINK -> SOURCE`, через пару сек `EVT MODE=SRC` (на COM3)
6. В колонке Mifa — радио. Повторное «0» — возврат в SINK.

## Протокол UART v1 (S3 <-> Wrover, 115200, строки с \n)

| Сообщение | Откуда | Смысл |
|---|---|---|
| `PING` / `PONG` | S3 -> W / W -> S3 | проверка живости канала |
| `BTOUT 1` / `BTOUT 0` | S3 -> W | включить/выключить маршрут BT_OUT |
| `OK BTOUT 1/0` | W -> S3 | принято, переключение началось |
| `ERR BTOUT BUSY` | W -> S3 | переключение уже идёт |
| `STAT` / `STAT MODE=SINK\|SRC CONN=0/1` | S3 -> W / W -> S3 | опрос состояния |
| `EVT MODE=SRC/SINK` | W -> S3 | фактическая роль сменилась (вкл. после фолбэка) |


быстрый тест для вебморды
Запомните на будущее связку — она теперь ваш инструмент для вебморды:

powershell
curl.exe -F "file=@routes.html" http://192.168.1.4/webboard
curl.exe -F "file=@routes.js"   http://192.168.1.4/webboard
залил → Ctrl+F5 в браузере → смотришь. Секунды на итерацию.