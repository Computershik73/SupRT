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
//
// ===== ui1 (перенос из Sup: messagemodel.cpp, messageview.cpp) =====
// Порядок - как у хранилища ядра: по времени, при равном - по приходу (seq
// ядра - rowid строки хранилища; ORDER BY ts, rowid, как у Sup ORDER BY
// m.ts, m.id с целым id): живое сообщение встаёт туда же, где оно окажется
// после перечитывания, и соседи одной секунды стоят в том порядке, в каком
// пришли, а не по случайному id WhatsApp. Строка без seq (неизвестно, когда
// пришла) встаёт после соседей своей секунды - как живое новое.
//
// Альбом (поле album ядра): подряд идущие строки с одним album и одним
// fromMe - один пузырь в первой (albumIds - её и следующих, сетка до 4 и
// «+N»), следующие - «ведомые» (albumFollower: пузырь пустой, высота 0).
// Признаки пересчитываются вокруг каждой вставки и удаления (refreshAround),
// как разделитель дня.
//
// Своё на странице без смены version (пузырь меняет только свою часть):
// flash - строка, к которой перешли (вспышка), failed - вложение не
// скачалось (значок «повторить»), voicePos / voiceTime - сыгранная часть
// голосового и «0:12 / 0:45», avatar - аватарка автора у последнего
// пузыря подряд от него в группе (showAvatar).
//
// Новые страницы снизу (переход к сообщению: окно не до конца) -
// appendNewer, кусками меньше 24 строк.
//
// ===== ui2 =====
// Ход загрузки или выгрузки вложения (событие progress ядра, около четырёх
// раз в секунду) - роль progress, без смены version: пузырь двигает полосу
// и «42 %» на месте. Конец передачи (готово, остановилась) снимает её; новые
// данные ядра её не трогают, кроме своего, переставшего быть «ещё не ушло»
// (status 1 -> другой: выгрузка кончилась), и скачанного файла.

#include <QtCore/QAbstractListModel>
#include <QtCore/QByteArray>
#include <QtCore/QDate>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonValue>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVector>

namespace wa {

class AvatarCache;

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

    // ===== ui1 =====
    QString album;          // id сообщения-альбома (фото и видео одного альбома)
    QString sendError;      // код отказа сервера («463»), status тогда 0
    bool resendable;        // ядро может отправить снова (resendable: запись в очереди)
    bool quotedFromMe;      // цитата нашего сообщения (quoted.fromMe ядра)
    QString quotedSender;   // jid автора цитаты (пусто - не назван)
    qint64 seq;             // порядок прихода в хранилище (rowid); 0 - не сказан
    // страничное, без смены version
    bool failed;            // вложение не скачалось - «повторить»
    bool flash;             // к этой строке перешли - вспышка
    double voicePos;        // сыгранная часть голосового 0…1; < 0 - не играется
    QString voiceTime;      // «0:12 / 0:45», пока голосовое в проигрывателе
    // признаки соседства (как showDay), со сменой version
    bool albumFollower;     // не первая строка альбома: рисует первая
    QStringList albumIds;   // первая строка альбома: id всех его строк по порядку
    bool showAvatar;        // группа: последний пузырь подряд от автора - аватарка
    // ===== /ui1 =====
    // ===== ui2: ход загрузки или выгрузки вложения (событие progress ядра),
    // страничное, без смены version; transferTotal 0 - передачи нет =====
    qint64 transferDone;
    qint64 transferTotal;

    MessageRow();
    static MessageRow fromJson(const QJsonObject &o);
    // Новые данные ядра; страничное (showDay, showSender, busy, playing) и
    // скачанный файл (если ядро его не прислало) остаются.
    void update(const QJsonObject &o);

    QDate day() const;
    bool isSystem() const { return kind == QLatin1String("system"); }
    bool canReply() const;
    // WhatsApp разрешает править свой текст 15 минут (ui1: и только то, что
    // не отказано сервером - status 0).
    bool canEdit() const;
    // «Удалить у всех» - своё, не отказанное сервером и не старше 60 часов
    // (ui1: WhatsApp - 2 суток 12 часов, Sup kRevokeMs; было двое суток).
    bool canDeleteForEveryone() const;
    bool isRead() const { return status >= 4; }
    // Своя реакция или пусто.
    QString myReaction() const;
    QJsonObject extraObject() const;
    // ui1: автор цитаты для показа - «Вы» только для quoted.fromMe; не
    // названный в чате один на один - собеседник; в группе - пусто.
    QString quoteAuthor() const;
    // ui1: альбом в несколько строк, первая (рисует сетку).
    bool albumLead() const { return albumIds.size() > 1; }
    // ui1: отправка не удалась (отказ сервера или ядро не смогло отправить:
    // status 0, sendError) - пузырь «не отправлено».
    bool sendFailed() const { return fromMe && status == 0 && !isSystem() && kind != QLatin1String("deleted"); }
    // «повторить отправку» - только когда ядро может: у сообщения есть запись
    // в очереди отправки (resendable). Нет её у отказов прежней версии ядра
    // (463 до очереди), у своих из истории с ошибкой, у файла, которого нет
    // («file»: снова не уйдёт) - wa_resend отказал бы каждый раз.
    bool canResend() const { return sendFailed() && resendable; }
    // ui2: идёт загрузка или выгрузка вложения (событие progress ядра).
    bool transferring() const { return transferTotal > 0; }
};

// ui1: порядок строк - как у хранилища ядра (ts, потом seq - по приходу);
// строка без seq - после строк своей секунды.
bool messageBefore(const MessageRow &a, const MessageRow &b);
// Голосовое или аудио Opus (ptt, ogg): системный проигрыватель ни на 8.1, ни
// на «десятке» его не играет - играется WAV ядра (wa_voice_wav).
bool opusAudio(const QString &kind, const QString &mime);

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
        ModelRole,          // сама модель (QObject *) - для пузыря
        // ui1
        FailedRole,         // вложение не скачалось
        FlashRole,          // вспышка строки, к которой перешли
        VoicePosRole,       // сыгранная часть голосового (double)
        VoiceTimeRole,      // «0:12 / 0:45»
        AvatarRole,         // аватарка автора у последнего пузыря подряд (группы)
        // ui2
        ProgressRole        // ход передачи вложения 0…1 (double); -1 - не идёт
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
    bool isGroup() const { return group_; }     // ui1: пузырь - место под аватарку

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

    // ===== ui1 =====
    // Страница новее последней строки (от новых к старым) - снизу, кусками.
    void appendNewer(const QJsonArray &newestFirst);
    void setFailed(const QString &id, bool failed);
    // Вспышка строки id (остальные гаснут); пусто - погасить.
    void setFlash(const QString &id);
    // Голосовое в проигрывателе: pos 0…1 и «0:12 / 0:45»; pos < 0 - больше не играет.
    void setVoicePosition(const QString &id, double pos, const QString &time);
    // Аватарки авторов (роль avatar): путь - у кэша, его смена - строкам автора.
    void setAvatars(AvatarCache *avatars);
    // Признаки соседства вокруг строки row (альбом, день, имя, аватарка).
    void refreshAround(int row);
    // Строка, которая рисует сообщение id: у альбома - его первая (ведомые -
    // пустые строки высотой 0, к ним не прокрутить и не мигнуть). Пусто - нет.
    QString leadOf(const QString &id) const;

    // Ширина пузыря (Sup messageview: maxText = w*3/4 - pad - indent).
    // Пузырь не шире четырёх пятых окна, на телефоне ~300 точек, на широком
    // окне стола - не больше kMaxBubble.
    static double maxBubbleWidth(double pageWidth);
    // Чужой пузырь группы стоит правее, за колонкой аватарки автора: на её
    // отступ (kAvatarIndent) он и уже, иначе фото и альбомы шириной в пузырь
    // обрезало бы справа (400 точек телефона - место под пузырь 296).
    static double bubbleWidth(double maxWidth, bool groupOther);
    enum {
        kMinBubble = 240,
        kMaxBubble = 520,
        kSideMargin = 12,       // пузырь от края окна
        kFarMargin = 48,        // и от другого края
        kAvatarColumn = 52,     // колонка аватарки чужих пузырей группы
        kAvatarGap = 4,         // пузырь от колонки аватарки
        kAvatarIndent = kAvatarColumn + kAvatarGap - kSideMargin
    };
    // ===== /ui1 =====

    // ===== ui2: ход передачи вложения (событие progress ядра) =====
    // done из total байт; done < 0 (остановилась: ошибка, отмена, обрыв) или
    // done >= total (готово) - передачи больше нет. Меняется только роль
    // progress (пузырь двигает полосу на месте), у ведомой строки альбома -
    // и у первой: она рисует сетку и показывает ход всего альбома.
    void setProgress(const QString &id, qint64 done, qint64 total);
    // Роль progress строки row: 0…1, у первой строки альбома - всех его
    // строк, что передаются; -1 - ничего не передаётся.
    double progressAt(int row) const;
    // Что останавливать по «✕» пузыря id: само сообщение, у первой строки
    // альбома - все его строки, что передаются сейчас или ждут загрузки
    // (busy: в очереди, ещё без хода).
    QStringList transfersOf(const QString &id) const;
    // ===== /ui2 =====

Q_SIGNALS:
    void countChanged();

private:
    void changed(int row, const QVector<int> &roles);
    static QVector<int> viewRoles();
    void onAvatar(const QString &jid);      // ui1
    void touchAlbumLead(int row);           // ui1: строка альбома сменилась - перестроить первую
    void progressChanged(int row);          // ui2: роль progress строки (и первой строки её альбома)

    QVector<MessageRow> rows_;
    bool group_;
    AvatarCache *avatars_;                  // ui1: может не быть (тесты)
};

} // namespace wa
