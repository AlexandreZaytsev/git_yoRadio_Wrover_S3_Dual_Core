/* ============================================================
   wrlink.h — UART-канал к BT-плечу (Wrover), этап 9, протокол v1.
   Задача-приёмник читает ответы (OK/ERR/EVT/STAT) и пишет их в
   Serial с префиксом [WROVER]. Состояние BT_OUT зеркалится из
   EVT-строк и из STAT-ответов — так флаг синхронизируется после
   бута S3 при любом порядке включения плат (STAT-опрос раз в 2 с
   до первого сообщения Wrover).

   sendBtname(const char* name) — имя BT-цели, ретрай до ACK
   ============================================================ */
   
#ifndef WRLINK_H
#define WRLINK_H
#include <Arduino.h>

/* wrlink — UART-канал к BT-плечу (Wrover), этап 9, протокол v1.
   Задача-приёмник читает ответы (OK/ERR/EVT) и пишет их в Serial
   с префиксом [WROVER]. Состояние BT_OUT зеркалится из EVT-строк. */
namespace wrlink {
void init();               // UART1 + задача приёма; в конце — PING
void sendBtout(bool on);   // команда BT_OUT; фактическая роль приходит EVT'ом
bool btoutOn();            // последнее известное состояние BT_OUT
bool statSeen();           // Wrover хоть раз сообщил свой режим (синхронизация после бута)
void ping();               // проверка живости канала

/* этап 9, шаг 4: метаданные BT и уведомление о смене BT_OUT */
bool btoutChanged();                // true один раз после смены роли BT_OUT
bool metaPending();                 // есть свежие META
const char* metaArtist();
const char* metaTitle();
void metaTaken();                   // забрать и сбросить pending

void sendBtname(const char* name); // имя BT-цели: отправка + ретрай до ACK

}
#endif
