#pragma once

// Поток событий ядра: wa_next_event по кругу, события - пачками на поток окна.
//
// Пачками, а не по одному: после долгого отсутствия сообщения приходят
// сотнями, и по пробуждению окна на каждое список встал бы. Ожидание - 1000 мс,
// пока пачка пуста, и 0, пока в ней что-то есть: накопившееся уходит, как
// только ядро замолчало, а не через секунду. Пачка - не больше 200 событий.
// Всё как в WaClient.Pump C#-приложения.
//
// События "log" (журнал BaileysCPP) пишутся в журнал прямо отсюда и до
// окна не доходят: журналу поток окна не нужен.
//
// Разбор JSON - здесь же, на этом потоке; QJsonObject разделяется неявно с
// атомарным счётчиком, копии через потоки безопасны. Пачка уходит замыканием
// через CallHome (wa/corecall.h) и не выполняется, если получателя уже нет.
//
// Остановка - requestInterruption(): цикл проверяет его между вызовами, то
// есть ждать её не больше одного ожидания (1 с). Ядро уничтожается только
// после остановки насоса: очередь событий закрывается в деструкторе клиента
// ядра, и ждущий в ней поток иначе читал бы освобождённое.

#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QThread>
#include <QtCore/QVector>

#include <functional>

#include "wa_core.h"

namespace wa {

class CallHome;

class EventPump : public QThread
{
public:
    enum { kMaxBatch = 200, kIdleWaitMs = 1000 };

    typedef std::function<void (const QVector<QJsonObject> &)> Deliver;

    // deliver выполняется на потоке home, пока жив target.
    EventPump(wa_client *client, CallHome *home, QObject *target, const Deliver &deliver);

protected:
    void run() override;

private:
    wa_client *client_;
    CallHome *home_;
    QPointer<QObject> target_;
    Deliver deliver_;
};

} // namespace wa
