#pragma once

// Переписка одного чата - список сообщений страницы чата, от старых к новым,
// последние внизу (Models/MessageItem.cs и список ChatPage.xaml.cs
// C#-приложения).
//
// MessageRow - сообщение, как его отдало ядро (Store::writeMessage), по
// полям, плюс то, что знает только страница: разделитель дня над ним
// (showDay), имя отправителя (showSender), «качается» (busy), «играет»
// (playing). Пузырь (app/controls/messagebubble) строится по строке целиком
// заново: видов у сообщений два десятка, и своя разметка на каждый вышла бы
// и длиннее, и медленнее. Поэтому у строки есть version - и пузырь
// перестраивается, когда она сменилась.
//
// version берётся из одного счётчика на всё приложение, а не «старая + 1»:
// контейнеры ListView переиспользуются, и пузырь, доставшийся другому
// сообщению, должен увидеть смену номера всегда - у двух разных сообщений
// одинаковых номеров не бывает. Номер меняется при любом изменении, от
// которого меняется вид: новые данные ядра, showDay/showSender, скачанный
// файл. busy и playing - отдельные роли без смены номера: пузырь меняет
// кольцо ожидания и значок «играть» на месте, не перестраиваясь.
//
// Роли - готовые для показа (время, галочки, разделитель дня, имя -
// строками), но сам пузырь берёт строку целиком через at(row): XAML-у роли
// нужны для version/busy/playing и для имени строки (DisplayRole - его
// читает экранный диктор), остальные - для простых шаблонов и проверок.
// Роль model отдаёт саму модель: по ней пузырь находит, чью строку он
// показывает (qx::rowOf даёт номер строки, а модель - её данные), без общих
// статических указателей между страницами.
//
// Правила моста XAML (docs/qt-architecture.md): перемещения нет вовсе
// (место меняет только вставка по времени), вставка 24 строк и больше
// сбросила бы список и прокрутку - поэтому старшие страницы вставляются
// кусками меньше 24 строк, ближний к видимому кусок первым. Первая страница
// чата - честный сброс: её и так показывают с конца.

#include <QtCore/QAbstractListModel>
#include <QtCore/QByteArray>
#include <QtCore/QDate>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonValue>
#include <QtCore/QString>
#include <QtCore/QVector>

namespace wa {

struct MessageReaction {
    QString emoji;
    int count;
    bool mine;

    MessageReaction() : count(0), mine(false) {}
};

struct MessageRow {
    QString chat;
    QString id;
    bool fromMe;
    QString sender;
    QString senderName;
    qint64 ts;
    // text, image, video, gif, ptv, audio, ptt, document, sticker, location,
    // live_location, contact, poll, event, group_invite, call_log, system,
    // deleted, unsupported
    QString kind;
    QString text;
    int status;             // 0 - ошибка ... 4 - прочитано, 5 - прослушано
    bool forwarded;
    bool edited;
    bool viewOnce;

    QString quotedId;       // пусто - без цитаты
    QString quotedSenderName;
    QString quotedText;
    QString quotedKind;

    bool hasMedia;
    QString mime;
    int width;
    int height;
    qint64 seconds;
    qint64 size;
    QString fileName;
    bool animated;
    bool lottie;
    QByteArray thumb;       // JPEG превью прямо из сообщения
    QByteArray waveform;    // 64 столбика громкости 0…100 (голосовые)
    QString mediaPath;      // скачанный файл вложения, когда он есть

    QJsonValue extra;       // по виду: место, опрос, звонок, служебное
    QVector<MessageReaction> reactions;
    QJsonObject raw;        // как пришло от ядра: то же ещё раз - не перестраивать

    bool showDay;           // над сообщением - разделитель дня
    bool showSender;        // имя отправителя над пузырём (группы, первое подряд)
    bool playing;           // голосовое играет сейчас
    bool busy;              // вложение качается
    int version;            // меняется при каждом изменении вида

    MessageRow();
    static MessageRow fromJson(const QJsonObject &o);
    // Новые данные ядра; страничное (showDay, showSender, busy, playing) и
    // скачанный файл (если ядро его не прислало) остаются.
    void update(const QJsonObject &o);

    QDate day() const;
    bool isSystem() const { return kind == QLatin1String("system"); }
    bool canReply() const;
    // WhatsApp разрешает править свой текст 15 минут.
    bool canEdit() const;
    // «Удалить у всех» - своё и не старше двух суток.
    bool canDeleteForEveryone() const;
    bool isRead() const { return status >= 4; }
    // Своя реакция или пусто.
    QString myReaction() const;
    QJsonObject extraObject() const;
};

class MessageModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Role {
        IdRole = Qt::UserRole + 1,
        KindRole,
        FromMeRole,
        TextRole,           // без разметки
        TimeRole,           // «12:30»
        TicksRole,          // галочки своего, пусто у чужого
        ReadRole,
        DayRole,            // «вчера» над первым сообщением дня, иначе пусто
        SenderRole,         // имя над первым подряд в группе, иначе пусто
        QuoteAuthorRole,
        QuoteTextRole,
        VersionRole,
        BusyRole,
        PlayingRole,
        ModelRole           // сама модель (QObject *) - для пузыря
    };
    enum { kBulkChangeThreshold = 24, kChunkRows = kBulkChangeThreshold - 1 };

    explicit MessageModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return rows_.size(); }
    bool isEmpty() const { return rows_.isEmpty(); }
    // Строка по номеру; номер - из qx::rowOf (живой, не устаревает).
    const MessageRow &at(int row) const { return rows_.at(row); }
    int indexOf(const QString &id) const;
    const MessageRow *find(const QString &id) const;

    // Группа: имена отправителей над пузырями.
    void setGroup(bool group);

    // Последняя страница чата (ядро отдаёт от новых к старым) - вместо всего.
    void reset(const QJsonArray &newestFirst);
    // Страница старше первой строки (от новых к старым) - сверху, кусками.
    void prependOlder(const QJsonArray &newestFirst);
    // Новое (или уже известное) сообщение: известное - обновить, новое -
    // на место по времени (обычно в конец). Номер строки или -1.
    int upsert(const QJsonObject &message);
    // message_update: только известное.
    bool update(const QJsonObject &message);
    bool remove(const QString &id);

    void setBusy(const QString &id, bool busy);
    void setPlaying(const QString &id, bool playing);
    void setMediaPath(const QString &id, const QString &path);

    // Разделители дней и имена для строк [from, from + count) - как
    // ChatPage.Refresh в C#; изменившиеся получают новый version.
    void refresh(int from, int count);

    static int nextVersion();

Q_SIGNALS:
    void countChanged();

private:
    void changed(int row, const QVector<int> &roles);
    static QVector<int> viewRoles();

    QVector<MessageRow> rows_;
    bool group_;
};

} // namespace wa
