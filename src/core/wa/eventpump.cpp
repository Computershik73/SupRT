#include "pch_qt.h"
#include "wa/eventpump.h"

#include "json/jsonread.h"
#include "log/log.h"
#include "wa/coreapi.h"
#include "wa/corecall.h"

namespace wa {

EventPump::EventPump(wa_client *client, CallHome *home, QObject *target, const Deliver &deliver)
    : client_(client)
    , home_(home)
    , target_(target)
    , deliver_(deliver)
{
    setObjectName(QStringLiteral("wa-events"));
}

void EventPump::run()
{
    const CoreApi &api = core();
    QVector<QJsonObject> batch;
    while (!isInterruptionRequested()) {
        int len = 0;
        char *raw = api.wa_next_event(client_, batch.isEmpty() ? int(kIdleWaitMs) : 0, &len);
        if (raw) {
            const QJsonObject e = json::parseObject(takeBuffer(raw, len));
            if (e.isEmpty())
                continue;
            // Журнал ядра - сразу в файл, не через окно.
            if (json::str(e, "type") == QLatin1String("log")) {
                Log::write(QStringLiteral("core"), json::str(e, "level") + QLatin1Char(' ') + json::str(e, "text"));
                continue;
            }
            batch.append(e);
            if (batch.size() < int(kMaxBatch))
                continue;
        }
        if (batch.isEmpty())
            continue;
        const Deliver deliver = deliver_;
        const QVector<QJsonObject> ready = batch;
        home_->post(target_, [deliver, ready]() { deliver(ready); });
        batch.clear();
    }
}

} // namespace wa
