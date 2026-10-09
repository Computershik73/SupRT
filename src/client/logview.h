#pragma once

// Журнал на экране (Pages/LogPage.xaml.cs C#): DataContext LogPage, свой на
// каждое открытие (WaSession::createLogView).
//
// Показывается файл (whatsapp.log, а если он пуст - прошлое поколение):
// то, что было до падения, лежит именно там, а не в памяти. Только хвост -
// последние 60 000 знаков: TextBlock с сотнями тысяч знаков на телефоне
// неподъёмен. Если пишутся только падения, сверху - как включить подробный.
//
// Файл читается не на потоке окна (своя очередь из одного потока,
// wa/corecall.h): журнал до полумегабайта на двоих поколениях, телефонная
// флешка - не мгновенная, а поток окна не ждёт никогда. Очередь одна и по
// порядку, поэтому «очистить» и следом «показать» не перепутаются.
//
// Сохранение целиком (не хвост) - туда, куда укажет человек: выбор файла -
// дело страницы (app/platform/filepicking), здесь - только текст для него
// (saveReady).

#include <QtCore/QObject>
#include <QtCore/QString>

#include <functional>

namespace wa {

class CallHome;
class CallLane;

class LogView : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString text READ text NOTIFY textChanged)

public:
    enum { kTailChars = 60000 };

    explicit LogView(QObject *parent = nullptr);
    ~LogView();

    QString text() const { return text_; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void clear();
    // Журнал целиком - придёт сигналом saveReady.
    void requestSave();

Q_SIGNALS:
    void textChanged();
    void saveReady(const QString &text);

private:
    void post(const std::function<QString ()> &work, const std::function<void (const QString &)> &done);

    CallLane *lane_;
    CallHome *home_;
    QString text_;
};

} // namespace wa
