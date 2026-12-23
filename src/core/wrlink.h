/* ============================================================
   wrlink.h — канал S3 <-> Wrover по UART1.
   Этап 9, шаги 1–2 (протокол v1.1): BT-скан — sendBtscan() шлёт
   BTSCAN=1; результаты BTDEV=MAC|имя копятся в таблицу wrlink,
   BTSCAN DONE n готовит список к выдаче; sendBtmac() — выбор
   цели по MAC (NVS Wrover). Список живёт в RAM до ребута.
   ============================================================ */
#ifndef WRLINK_H
#define WRLINK_H

namespace wrlink {
  void init();
  void ping();

  void sendBtout(bool on);          // BTOUT 1/0 — включить/выключить BT_OUT
  bool btoutOn();                   // фактическое состояние BT_OUT (по EVT/STAT)
  bool statSeen();                  // Wrover хоть раз сообщил свой режим

  // этап 9, шаг 4: имя BT-цели и метаданные
  void sendBtname(const char* name);
  bool btoutChanged();
  bool metaPending();
  const char* metaArtist();
  const char* metaTitle();
  void metaTaken();

  // этап 9, шаги 1–2: BT-скан (протокол v1.1)
  void sendBtscan();               // BTSCAN=1: старт скана на Wrover (~10 с)
  void sendBtmac(const char* mac); // BTMAC=xx:xx:.. выбор цели, NVS Wrover
  void sendBtconn(const char* mac); // Б2: принудительный коннект — разрыв + коннект по MAC

  bool scanReady();                // DONE получен — список готов
  int  scanCount();                // сколько устройств в последнем скане (0..16)
  const char* scanMac(int i);      // MAC устройства i ("" вне диапазона)
  const char* scanName(int i);     // имя устройства i ("" вне диапазона)
  void scanClear();                // очистить таблицу и снять флаг готовности

// алиса (Б2): событие коннекта от Wrover (строки CONN=1/0)
  bool connPending(int8_t& out);   // true — есть непрочитанное событие, out: 1 = коннект, 0 = разрыв
}

#endif // WRLINK_H
