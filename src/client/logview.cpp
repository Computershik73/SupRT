#include "pch_qt.h"
#include "logview.h"

#include <QtCore/QPointer>

#include "log/log.h"
#include "wa/corecall.h"

namespace wa {
namespace {

const unsigned long kStopMs = 1500;

// Хвост журнала для экрана (рабочий поток).
QString tail()
{
    QString text = Log::read();
    if (text.size() > LogView::kTailChars)
        text = QStringLiteral("…\n") + text.right(LogView::kTailChars);
    if (!Log::writesEverything())
        text = QStringLiteral("(пишутся только падения; подробный журнал включается в настройках)\n\n") + text;
    return text;
}

} // namespace

LogView::LogView(QObject *parent)
    : QObject(parent)
    , lane_(new CallLane(QStringLiteral("wa-log"), 1))
    , home_(new CallHome)
{
    lane_->start();
    refresh();
}

LogView::~LogView()
{
    // Чтение файла коротко; если поток всё же занят - и он, и получатель
    // его ответа остаются до конца процесса (как в WaClient).
    if (lane_->stop(kStopMs)) {
        delete lane_;
        delete home_;
    }
}

void LogView::post(const std::function<QString ()> &work, const std::function<void (const QString &)> &done)
{
    const QPointer<QObject> guard(this);
    CallHome *home = home_;
    lane_->post([work, done, guard, home]() {
        const QString result = work();
        home->post(guard, [done, result]() { done(result); });
    });
}

void LogView::refresh()
{
    LogView *self = this;
    post(&tail, [self](const QString &text) {
        if (text == self->text_)
            return;
        self->text_ = text;
        Q_EMIT self->textChanged();
    });
}

void LogView::clear()
{
    LogView *self = this;
    post([]() {
        Log::clear();
        return tail();
    }, [self](const QString &text) {
        // Тот же текст после очистки - всё равно сказать: страница
        // прокручивает к концу по этому сигналу.
        self->text_ = text;
        Q_EMIT self->textChanged();
    });
}

void LogView::requestSave()
{
    LogView *self = this;
    post(&Log::read, [self](const QString &text) { Q_EMIT self->saveReady(text); });
}

} // namespace wa
