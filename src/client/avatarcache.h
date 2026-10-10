#pragma once

// Пути к аватаркам - по запросу, не больше двух запросов разом (Ui/Avatars.cs
// C#-приложения).
//
// Ядро само держит аватарки файлами (сутки, отсутствие - шесть часов) и
// отдаёт путь; здесь - только кто и когда спрашивает. Спрашивает модель:
// первое чтение роли avatar строкой, которую XAML показал (QModelProxy
// создаёт строки лениво, в GetAt), и есть «строка видна» - так же, как
// ContainerContentChanging в C#. Из data() запрос не уходит: data() может
// звать сам XAML посреди разметки, поэтому запрос встаёт в очередь, а
// очередь разбирается нулевым таймером.
//
// Очередь - последним пришёл, первым ушёл: при быстрой прокрутке списка из
// сотен чатов первыми идут строки, видные сейчас, а не пролистанные.
//
// Неудача (нет связи) не запоминается навсегда: retryFailed() при открытии
// соединения спрашивает заново. Пустой путь - тоже: ядро отвечает им и на
// «аватарки нет или скрыта», и на «нет связи, а файла ещё нет»; повтор после
// подключения у ядра дешёвый (отметка «нет» в кэше на шесть часов).
//
// Сменилась аватарка (событие avatar) - forget(): путь к файлу у ядра тот же,
// а картинка в кэше загрузчика старая, поэтому сначала forgotten(path) -
// app/ выбрасывает её из кэша, - потом changed(jid), и строка спросит снова.

#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>

namespace wa {

class WaClient;

class AvatarCache : public QObject
{
    Q_OBJECT
public:
    enum { kMaxInFlight = 2 };

    AvatarCache(WaClient *client, QObject *parent = nullptr);

    // Путь к файлу аватарки или пусто, пока он не известен (или его нет).
    // Первый вызов для jid ставит его в очередь.
    QString path(const QString &jid);
    // ui1: путь, если уже известен, - без запроса (строки, для которых
    // спрашивать не стоит: тысячный участник большой группы).
    QString known(const QString &jid) const;
    // ui1: о jid уже спрашивали (в очереди, в пути, известен или не вышло).
    bool contains(const QString &jid) const { return entries_.contains(jid); }
    // ui1: ещё не начатые запросы этих jid - прочь (страница, которой они
    // были нужны, ушла); спросятся снова при следующем path().
    void dropQueued(const QStringList &jids);
    void forget(const QString &jid);
    void retryFailed();
    // ui2: файл картинки по этому пути сменился (большая аватарка: ядро
    // перекачало её в тот же файл) - выбросить её из кэша загрузчика.
    void forgetFile(const QString &path);

Q_SIGNALS:
    // Путь для jid стал известен (или пропал) - перечитать.
    void changed(const QString &jid);
    // Картинку по этому пути выбросить из кэша загрузчика.
    void forgotten(const QString &path);

private:
    void schedule();
    void pump();

    enum State { Queued, Fetching, Known, Failed };
    struct Entry {
        State state;
        QString path;
        Entry() : state(Queued) {}
    };

    WaClient *client_;
    QHash<QString, Entry> entries_;
    QStringList queue_;
    int inFlight_;
    bool scheduled_;
};

} // namespace wa
