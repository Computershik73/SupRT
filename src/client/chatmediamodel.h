#pragma once

// Медиа чата одного вида - фото и видео, документы, аудио, ссылки (перенос
// из Sup: ChatMediaModel, queries::chatMedia; у нас запрос - ядру,
// wa_get_chat_media, docs/core-api.md «Хранилище»).
//
// Строки - сообщения ядра от новых к старым, страницами по kPage (ещё -
// loadMore по прокрутке вниз). Вид: media (фото, видео и GIF вместе - сетка
// галереи и стрелки просмотра), files, audio, links; photos и videos - тоже
// можно. Роли готовы для строк галереи: название (имя файла, ссылка,
// «Голосовое сообщение»), подробности («12.03.2026 · 1,2 МБ · 0:42»), ссылка
// (первая в тексте, www. - с http://, как Sup firstLink), кто и когда.
// Плитку фото и видео рисует app/controls/mediacell по строке целиком (роль
// model отдаёт саму модель, как у переписки): превью из сообщения - байтами,
// а байты через привязку не передать.
//
// Модель живёт, пока открыта страница, и правится событиями ядра без
// перечитывания (Sup перечитывал раз в секунду, но здесь перечитывание - это
// сброс списка и прокрутки): новое сообщение того же вида - сверху, правка
// (скачан файл, удалено у всех) - на месте или прочь, удалённое у меня -
// прочь. Страницы - вставками в конец кусками меньше 24 строк (правило моста).
//
// loadUntil(id) - страницы, пока id не окажется среди строк (просмотр
// открыли на старом фото); loadAll() - до конца (счётчик «N из M» просмотра),
// но не больше kMaxRows (превью каждой строки - в памяти телефона).

#include <QtCore/QAbstractListModel>
#include <QtCore/QByteArray>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtCore/QVector>

namespace wa {

class WaClient;

struct MediaItem {
    QString chat;
    QString id;
    QString kind;           // image, video, gif, ptv, document, audio, ptt, text
    bool fromMe;
    QString sender;
    QString senderName;
    qint64 ts;
    qint64 seq;             // порядок прихода (rowid хранилища), 0 - не сказан
    QString text;
    QString fileName;
    QString mime;
    qint64 size;
    qint64 seconds;
    int width;
    int height;
    QByteArray thumb;       // JPEG превью из сообщения
    QString path;           // скачанный файл, когда есть
    bool busy;              // качается
    bool failed;            // не скачалось
    int version;            // сменился вид плитки - перестроить

    MediaItem();
    static MediaItem fromJson(const QJsonObject &o);
    bool isVideo() const;
    bool isVisual() const;
    // Первая ссылка в тексте (Sup firstLink): www. - с http://.
    QString link() const;
    // «Вы», имя или номер автора.
    QString who() const;
    // Голосовое Opus (ptt, ogg): система его не играет - через WAV ядра.
    bool isOpus() const;
};

class ChatMediaModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(bool emptyShown READ emptyShown NOTIFY loadingChanged)
public:
    enum Role {
        IdRole = Qt::UserRole + 1,
        KindRole,
        TitleRole,          // имя файла, ссылка, «Голосовое сообщение» …
        DetailRole,         // «12.03.2026 · 1,2 МБ · 0:42 · качается…»
        LinkRole,
        GlyphRole,          // значок строки (Segoe UI Symbol)
        DurationRole,       // видео: «0:42», GIF: «GIF»
        WhoRole,
        StampRole,          // «12.03.2026, 14:05»
        VersionRole,
        BusyRole,
        FailedRole,
        ModelRole           // сама модель - для плитки (app/controls/mediacell)
    };
    enum { kPage = 60, kBulkChangeThreshold = 24, kChunkRows = kBulkChangeThreshold - 1, kMaxRows = 1000 };

    ChatMediaModel(WaClient *client, const QString &chat, const QString &kind, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString chat() const { return chat_; }
    QString kind() const { return kind_; }
    int count() const { return rows_.size(); }
    bool loading() const { return loading_; }
    bool loaded() const { return loaded_; }
    // Загружено и пусто - «Фото и видео нет» (страница).
    bool emptyShown() const { return loaded_ && !loading_ && rows_.isEmpty(); }
    bool hasMore() const { return hasMore_; }
    const MediaItem &at(int row) const { return rows_.at(row); }
    int indexOf(const QString &id) const;
    const MediaItem *find(const QString &id) const;

    // Первая страница (повторный вызов - ничего, если уже грузили).
    void load();
    // Следующая страница (прокрутка вниз).
    void loadMore();
    // Страницы, пока id не среди строк или страниц больше нет.
    void loadUntil(const QString &id);
    // Все страницы (до kMaxRows).
    void loadAll();

    void setMediaPath(const QString &id, const QString &path);
    void setBusy(const QString &id, bool busy);
    void setFailed(const QString &id, bool failed);

    // Подходит ли сообщение под вид (как WHERE ядра).
    static bool matches(const QString &kind, const QJsonObject &message);

Q_SIGNALS:
    void countChanged();
    void loadingChanged();
    // Пришла страница (или нечего было грузить).
    void pageLoaded();

private:
    void fetch();
    void append(const QJsonArray &newestFirst);
    void onMessage(const QString &chat, const QJsonObject &message);
    void onUpdated(const QString &chat, const QJsonObject &message);
    void onDeleted(const QString &chat, const QString &id);
    void insertTop(const MediaItem &item);
    void removeAt(int row);
    void changed(int row, const QVector<int> &roles);
    void setLoading(bool value);

    WaClient *client_;
    QString chat_;
    QString kind_;
    QVector<MediaItem> rows_;
    bool loading_;
    bool loaded_;
    bool hasMore_;
    QString until_;         // loadUntil: ждём этот id
    bool all_;              // loadAll: до конца
};

} // namespace wa
