#pragma once

// Учётная запись WhatsApp - единственная на приложение (Core/WaClient.cs
// C#-приложения без всего, что касается окна).
//
// Всё настоящее делает ядро (WaCore.dll): держит соединение, шифрует,
// переподключается, пишет переписку в своё хранилище. Здесь - мост:
//
//   * события ядра забирает свой поток (wa/eventpump.h) и отдаёт на поток
//     окна пачками; здесь они разбираются по типам в сигналы;
//   * каждый вызов ядра уходит в очередь рабочих потоков (wa/corecall.h), а
//     ответ - замыканием обратно на поток окна. Поток окна не ждёт никогда.
//
// Исключение - start(): создание клиента ядра, проверка привязки и запуск
// соединения - на потоке окна, как и в C#. Это работа с локальными файлами
// без сети, а от её результата зависит, какую страницу показать первой.
//
// Очереди: запросы к хранилищу - одна по порядку; действия (отправка,
// чаты, привязка) - два потока; загрузки вложений - два; аватарки - свои два
// (не больше двух запросов разом, как семафор Avatars в C#: иначе список из
// сотни чатов открыл бы сотню соединений).
//
// Ответ Reply доставляется, только если жив ctx (QPointer): ушедшая страница
// или удалённая модель результата не получат. ctx null - получатель сам
// WaClient.
//
// Строки - UTF-8 в обе стороны (QString::fromUtf8 / toUtf8), запросы -
// QJsonObject в компактном JSON (docs/core-api.md).

#include <QtCore/QByteArray>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVector>

#include <functional>
#include <memory>

#include "wa_core.h"

namespace wa {

class CallHome;
class CallLane;
class EventPump;
class Settings;
class StreamSource;

// Ответ ядра на один вызов.
struct Reply {
    bool ok;
    QByteArray data;    // для функций, отдающих буфер (JSON, путь, код)
    int value;          // для функций, отдающих число
    QString error;      // wa_last_error() при неудаче

    Reply() : ok(false), value(0) {}

    // «не подключено» - ждать соединения, а не жаловаться.
    bool notConnected() const;
    QJsonObject object() const;
    QJsonArray array() const;
    QString text() const;
};

typedef std::function<void (const Reply &)> ReplyHandler;
// Открытый поток вложения (размер и тип уже спрошены) или ошибка.
typedef std::function<void (const std::shared_ptr<StreamSource> &source, const QString &error)> StreamHandler;

class WaClient : public QObject
{
    Q_OBJECT
public:
    explicit WaClient(QObject *parent = nullptr);
    ~WaClient();

    // ----- запуск (поток окна) -----

    // Прокси из настроек одной строкой, как её понимает сеть BaileysCPP:
    // http://, https:// (CONNECT) или socks5h:// (имена разрешает прокси - там,
    // где DNS WhatsApp не отвечает, иначе не дойти). Пусто - напрямую.
    static QString proxyUrl(const Settings &settings);
    // Параметры клиента ядра. device - как устройство называется в списке
    // связанных на телефоне ("Windows Phone" / "Windows").
    static QByteArray options(const QString &device, bool detailedLog, bool markOnline, bool fullHistory);
    // Прокси и выбор TLS - до подключения и после смены настроек. Ответ -
    // чем ядру не подошёл адрес прокси (wa_last_error), пусто - подошёл.
    // Неподходящий адрес ядро всё равно оставляет: соединения тогда падают
    // с этой ошибкой, а не идут мимо прокси.
    static QString applyNetwork(const QString &proxyUrl, int tlsBackend);

    // Создать клиента ядра и начать соединение. false - ядро не создало
    // клиента (startError()).
    bool start(const QString &dataDir, const QByteArray &options);
    QString startError() const { return startError_; }

    bool isCreated() const { return client_ != nullptr; }
    bool isRegistered() const { return registered_; }

    // connecting | qr | open | waiting | closed | logged_out | stopped
    QString state() const { return state_; }
    int stateReason() const { return reason_; }
    QString stateError() const { return error_; }
    bool isOpen() const { return state_ == QLatin1String("open"); }
    QString qr() const { return qr_; }
    QJsonObject me() const { return me_; }

    // ----- вызовы (ответ - на потоке окна) -----

    // Не ждать паузы между попытками: сеть вернулась, настройки сменились.
    void reconnectNow();

    void getChats(bool archived, const QString &search, QObject *ctx, const ReplyHandler &done);
    void getChat(const QString &jid, QObject *ctx, const ReplyHandler &done);
    // Сообщения чата, от новых к старым, раньше (beforeTs, beforeId) - или последние.
    void getMessages(const QString &chat, qint64 beforeTs, const QString &beforeId, int limit,
                     QObject *ctx, const ReplyHandler &done);
    void getMessage(const QString &chat, const QString &id, QObject *ctx, const ReplyHandler &done);
    void getContact(const QString &jid, QObject *ctx, const ReplyHandler &done);
    // Люди с номерами: сначала названные в телефонной книге.
    void getContacts(const QString &search, QObject *ctx, const ReplyHandler &done);
    void getGroup(const QString &jid, QObject *ctx, const ReplyHandler &done);
    // Своя учётная запись; удачный ответ обновляет me() и шлёт meChanged.
    void refreshMe(QObject *ctx, const ReplyHandler &done);
    // Есть ли у номера WhatsApp: text() ответа - jid или пусто.
    void findOnWhatsApp(const QString &phone, QObject *ctx, const ReplyHandler &done);
    void requestPairingCode(const QString &phone, QObject *ctx, const ReplyHandler &done);

    void sendText(const QString &chat, const QString &text, const QString &quotedId,
                  QObject *ctx, const ReplyHandler &done);
    void sendMedia(const QJsonObject &request, QObject *ctx, const ReplyHandler &done);
    void react(const QString &chat, const QString &id, bool fromMe, const QString &sender,
               const QString &emoji, QObject *ctx, const ReplyHandler &done);
    void deleteMessage(const QString &chat, const QString &id, bool fromMe, const QString &sender,
                       qint64 ts, bool forEveryone, QObject *ctx, const ReplyHandler &done);
    void editMessage(const QString &chat, const QString &id, const QString &text,
                     QObject *ctx, const ReplyHandler &done);
    void forward(const QString &fromChat, const QStringList &ids, const QString &to,
                 QObject *ctx, const ReplyHandler &done);
    void markRead(const QString &chat, QObject *ctx, const ReplyHandler &done);
    void sendPresence(const QString &chat, const QString &state, QObject *ctx, const ReplyHandler &done);
    void subscribePresence(const QString &jid, QObject *ctx, const ReplyHandler &done);
    // {"chat","archive"|"pin"|"muteUntilMs"|"markUnread"|"clear"|"delete"}
    void modifyChat(const QJsonObject &request, QObject *ctx, const ReplyHandler &done);
    // Новая группа: название и участники; ответ - её чат.
    void createGroup(const QString &subject, const QStringList &participants,
                     QObject *ctx, const ReplyHandler &done);
    // Попросить у телефона сообщения старше сохранённых (придут событием
    // history). value ответа: 1 - попросили, 0 - листать не от чего.
    void fetchHistory(const QString &chat, QObject *ctx, const ReplyHandler &done);
    // Запись с микрофона (WAV) -> голосовое Ogg/Opus: {"seconds","waveform"}.
    void encodeVoice(const QString &wavPath, const QString &oggPath, QObject *ctx, const ReplyHandler &done);
    void downloadMedia(const QString &chat, const QString &id, QObject *ctx, const ReplyHandler &done);
    void voiceWav(const QString &chat, const QString &id, QObject *ctx, const ReplyHandler &done);
    // Путь к аватарке или "" - если её нет или она скрыта. Очередь аватарок.
    void profilePicture(const QString &jid, bool full, QObject *ctx, const ReplyHandler &done);
    void networkInfo(QObject *ctx, const ReplyHandler &done);
    void logout(QObject *ctx, const ReplyHandler &done);
    // Поток вложения - чтение кусками (видео, wa/mediastream.h): открыт и
    // спрошен (wa_stream_info) на рабочем потоке. Закрывает получатель
    // (StreamSource::close() в streamLane()); если получателя к ответу уже
    // нет - закрывается сам.
    void openStream(const QString &chat, const QString &id, QObject *ctx, const StreamHandler &done);

Q_SIGNALS:
    void stateChanged(const QString &state);
    void qrReceived(const QString &code);
    void paired();
    void meChanged();
    void chatChanged(const QJsonObject &chat);
    void chatDeleted(const QString &jid);
    // notify - новое входящее, о котором стоит сказать.
    void messageReceived(const QString &chat, const QJsonObject &message, bool notify);
    void messageUpdated(const QString &chat, const QJsonObject &message);
    void messageDeleted(const QString &chat, const QString &id);
    // [{jid, state: available|unavailable|composing|recording|paused, lastSeen}]
    void presenceChanged(const QString &chat, const QJsonArray &presences);
    void callReceived(const QJsonObject &call);
    void avatarChanged(const QString &jid);
    // {messages, chats, progress, syncType}
    void historySynced(const QJsonObject &history);
    // Пачка событий разобрана - для того, что достаточно пересчитать раз на пачку.
    void batchDone();

private:
    enum LaneId { QueryLane, ActionLane, MediaLane, AvatarLane, LaneCount };
    typedef std::function<char *(wa_client *, int *)> BufferCall;
    typedef std::function<int (wa_client *)> IntCall;

    void callBuffer(LaneId lane, QObject *ctx, const ReplyHandler &done, const BufferCall &call);
    void callInt(LaneId lane, QObject *ctx, const ReplyHandler &done, const IntCall &call);
    void post(LaneId lane, QObject *ctx, const ReplyHandler &done,
              const std::function<Reply (wa_client *)> &job);
    void deliverBatch(const QVector<QJsonObject> &events);
    void deliver(const QJsonObject &e);

    wa_client *client_;
    CallHome *home_;
    CallLane *lanes_[LaneCount];
    EventPump *pump_;
    bool registered_;
    QString startError_;
    QString state_;
    int reason_;
    QString error_;
    QString qr_;
    QJsonObject me_;
};

} // namespace wa
