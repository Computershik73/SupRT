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
// Исключения - start(): создание клиента ядра, проверка привязки и запуск
// соединения - на потоке окна, как и в C#. Это работа с локальными файлами
// без сети, а от её результата зависит, какую страницу показать первой. И
// reconnectNow(), networkUp(), setForeground(): ядро только ставит отметку
// под своим коротким замком и будит свой цикл соединения (или ставит
// «в сети» в очередь своего сокета), - в очереди он ждал бы чужих вызовов, а
// ждать ему нечего; а две очереди действий переставили бы «в сети» и «не в
// сети», пришедшие подряд.
//
// Очереди - FIFO, и каждая своя, чтобы короткое не ждало долгого (в C#
// каждый вызов был своим Task.Run и не ждал никого):
//   * хранилище - один поток, по порядку;
//   * отправка - один поток: текст, вложение, стикер, «повторить»
//     (wa_send_text, wa_send_media, wa_send_sticker, wa_resend). С ядром
//     этапа «действия» это только запись строки «ещё не ушло» в его
//     хранилище - выгружает и отправляет ядро само, своими потоками, - так
//     что ответ приходит сразу и ничего сетевого не ждёт (строка ввода не
//     остаётся выключенной, пока ActionLane занята сервером). Один поток -
//     это и порядок: в каком порядке отправки вызваны, в таком лягут их
//     строки и уйдут сообщения (ядро шлёт по порядку прихода), - текст
//     ответа раньше файлов, файлы полосы по одному, голосовое за ними;
//   * действия - два: правка, «прочитано», «печатает…», реакции,
//     удаление, чаты, пересылка, состав группы, привязка - короткие запросы
//     к серверу;
//   * выгрузки - свой профиль (фото уходит внутри вызова) и новая группа -
//     свои два;
//   * вложения, о которых попросил человек (голосовое, документ, фото и
//     видео на весь экран, поток видео, кодирование голосового), - два;
//   * фото и стикеры, которые качаются сами (prefetchMedia), - свои два:
//     двадцать таких в новом чате не задерживают нажатое голосовое. Задание,
//     чей поставивший ушёл (флаг alive погашен - чат закрыт), пока ждало
//     очереди, в ядро уже не идёт; так же - отозванное («✕» альбома,
//     withdrawJob);
//   * аватарки - свои два (не больше двух запросов разом, как семафор
//     Avatars в C#: иначе список из сотни чатов открыл бы сотню соединений);
//   * «✕» передачи (cancelTransfer) - свой поток. Ядро только ставит отметку
//     под своим замком передач, но не начатую выгрузку ещё и отмечает
//     неудачей в хранилище - на потоке окна это ждало бы замка хранилища
//     (запись истории); а в очереди действий «✕» ждал бы до минуты за
//     запросами к серверу на плохой связи - как раз тогда, когда он нужен.
// Потоков всего - по одному-два на очередь: на телефоне с 512 МБ каждый
// поток - это и его стек.
//
// Ответ Reply доставляется, только если жив ctx (QPointer): ушедшая страница
// или удалённая модель результата не получат. ctx null - получатель сам
// WaClient.
//
// Строки - UTF-8 в обе стороны (QString::fromUtf8 / toUtf8), запросы -
// QJsonObject в компактном JSON (docs/core-api.md).

#include <QtCore/QAtomicInt>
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
// Жив ли тот, кто поставил задание: владелец гасит флаг (storeRelease(0)),
// и задание, ещё не начатое, в ядро не идёт. С любого потока.
typedef std::shared_ptr<QAtomicInt> AliveFlag;
inline AliveFlag makeAliveFlag() { return std::make_shared<QAtomicInt>(1); }
// ui2: одно задание, которое можно отозвать, пока оно ждёт очереди («✕»
// альбома: его фото, ещё не начатые, не должны качаться потом). 1 - ждёт,
// 2 - начато (ставит рабочий поток), 0 - отозвано. withdrawJob - с потока
// владельца: true - задание не начиналось и уже не начнётся (в ядро не идёт,
// ответа не будет - прибрать за ним надо самому), false - уже идёт (ответ
// придёт, остановить его может только ядро).
typedef std::shared_ptr<QAtomicInt> JobTicket;
inline JobTicket makeJobTicket() { return std::make_shared<QAtomicInt>(1); }
inline bool withdrawJob(const JobTicket &ticket) { return ticket && ticket->testAndSetOrdered(1, 0); }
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

    // Человек попросил (нажатие, «обновить», новые настройки сети): пауза
    // между попытками - сначала, и «закрыто» тоже пробует снова. Сразу, на
    // этом потоке (ядро только будит свой цикл соединения).
    void reconnectNow();
    // Сеть вернулась или приложение проснулось: ждущий повтора - сейчас.
    // «Закрыто» так и остаётся (440 - сессию открыли в другом месте: забрать
    // её обратно - выбить того). Сразу, на этом потоке.
    void networkUp();
    // Приложение впереди (окно видно и активно) и можно ли показывать «в
    // сети» (настройка): ядро «в сети», только пока верно и то и другое.
    // Сразу, на этом потоке.
    void setForeground(bool foreground, bool showOnline);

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
    // Вложение, о котором попросил человек (очередь вложений).
    void downloadMedia(const QString &chat, const QString &id, QObject *ctx, const ReplyHandler &done);
    // То же для просмотра на весь экран: ушли со страницы (alive погашен), а
    // задание ещё ждёт - в ядро не идёт и не держит очередь нажатого.
    void downloadMedia(const QString &chat, const QString &id, const AliveFlag &alive,
                       QObject *ctx, const ReplyHandler &done);
    // Вложение, которое качается само (фото, стикер в ленте): своя очередь.
    // Если к началу задания alive погашен - в ядро не идёт, ответа нет.
    // Телефон о повторной выгрузке не просит (WA_DL_NO_REUPLOAD: истёкшая
    // ссылка - сразу 410) - фото и стикер скачает нажатие. mayAskPhone (то,
    // что ничем другим не скачать) - просит, как downloadMedia. ticket -
    // это задание можно отозвать, пока оно ждёт (withdrawJob).
    void prefetchMedia(const QString &chat, const QString &id, const AliveFlag &alive,
                       QObject *ctx, const ReplyHandler &done, bool mayAskPhone = false,
                       const JobTicket &ticket = JobTicket());
    void voiceWav(const QString &chat, const QString &id, QObject *ctx, const ReplyHandler &done);
    // Путь к аватарке или "" - если её нет или она скрыта. Очередь аватарок.
    void profilePicture(const QString &jid, bool full, QObject *ctx, const ReplyHandler &done);
    void networkInfo(QObject *ctx, const ReplyHandler &done);
    // value ответа: 0 - WhatsApp сказали (телефон уберёт устройство), 1 - не
    // дозвались за 20 с, стёрто только здесь (телефон его ещё показывает).
    void logout(QObject *ctx, const ReplyHandler &done);
    // Поток вложения - чтение кусками (видео, wa/mediastream.h): открыт и
    // спрошен (wa_stream_info) на рабочем потоке. Закрывает получатель
    // (closeSource()); если получателя к ответу уже нет - закрывается сам.
    void openStream(const QString &chat, const QString &id, QObject *ctx, const StreamHandler &done);

    // ----- действия (actions): очередь отправки, передачи, профиль, стикеры -----
    //
    // С ядром этого этапа wa_send_text / wa_send_media отвечают сразу -
    // строкой «ещё не ушло» (status 1, часы): сообщение сначала ложится в
    // хранилище, а отправляет его само ядро (сейчас или при следующем
    // соединении). Неудача при связи - status 0 и sendError в
    // messageUpdated; resend() отправляет такое снова. Ход загрузок и
    // выгрузок - transferProgress (done -1: остановилось, done == total:
    // готово). docs/core-api.md, «Действия».

    // Наше неотправленное (status 0) - снова, тем же id (очередь отправки).
    void resend(const QString &chat, const QString &id, QObject *ctx, const ReplyHandler &done);
    // Остановить загрузку или выгрузку вложения (ждущая очереди выгрузка не
    // уйдёт); value ответа: 1 - остановлена, 0 - ничего не шло или уже не
    // остановить (текст уходит, файл выгружен - сообщение уходит). Своя
    // очередь: не ждёт ни запросов к серверу, ни потока окна.
    void cancelTransfer(const QString &chat, const QString &id, QObject *ctx, const ReplyHandler &done);
    // Стикер (файл WebP: избранный с телефона или увиденный в чате) - нашим;
    // ответ - строка «ещё не ушло», как у sendMedia.
    void sendSticker(const QString &chat, const QString &path, const QString &quotedId,
                     QObject *ctx, const ReplyHandler &done);
    // Панель стикеров: избранные с телефона, затем стикеры чатов (по одному
    // на файл, новые первыми). Очередь хранилища.
    void getStickers(int limit, QObject *ctx, const ReplyHandler &done);
    // «Сведения» человека с WhatsApp (или описание группы):
    // {"about","setAt"} (setAt - unix-секунды). Очередь аватарок.
    void getAbout(const QString &jid, QObject *ctx, const ReplyHandler &done);
    // Свой профиль: {"name"} | {"about"} | {"photo":путь} | {"removePhoto":true}.
    // Своя очередь выгрузок: фото уходит на сервер внутри вызова.
    void updateProfile(const QJsonObject &request, QObject *ctx, const ReplyHandler &done);
    // Сохранённая аватарка любой давности, без сети ("" - нет): показать
    // сразу, пока profilePicture спрашивает свежую. Очередь хранилища.
    void cachedProfilePicture(const QString &jid, bool full, QObject *ctx, const ReplyHandler &done);

    // ===== ui1: поиск, медиа чата, квитанции, окно вокруг сообщения =====
    // Хранилище ядра (очередь хранилища), docs/core-api.md «Хранилище».
    //
    // Окно вокруг сообщения (найденного, процитированного): after новее,
    // само, before старше - от новых к старым; [] - его нет.
    void getMessagesAround(const QString &chat, const QString &id, int before, int after,
                           QObject *ctx, const ReplyHandler &done);
    // Страница новее (afterTs, afterId) - от новых к старым.
    void getMessagesAfter(const QString &chat, qint64 afterTs, const QString &afterId, int limit,
                          QObject *ctx, const ReplyHandler &done);
    // Поиск по тексту сообщений: chat пусто - во всех; следующая страница -
    // beforeTs/beforeId последнего найденного.
    void searchMessages(const QString &query, const QString &chat, qint64 beforeTs, const QString &beforeId,
                        int limit, QObject *ctx, const ReplyHandler &done);
    // Медиа чата: kind - media (фото и видео), photos, videos, files, audio, links.
    void getChatMedia(const QString &chat, const QString &kind, qint64 beforeTs, const QString &beforeId,
                      int limit, QObject *ctx, const ReplyHandler &done);
    // Кто получил и прочитал наше сообщение (группы): [{jid, name, status, ts}].
    void getReceipts(const QString &chat, const QString &id, QObject *ctx, const ReplyHandler &done);
    // ===== /ui1 =====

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

    // ----- действия (actions) -----
    // Ход загрузки или выгрузки вложения сообщения: done из total байт (около
    // четырёх раз в секунду); done -1 - остановилась (ошибка, отмена, обрыв:
    // выгрузка потом пойдёт снова), done == total - готово.
    void transferProgress(const QString &chat, const QString &id, qint64 done, qint64 total);
    // Избранные стикеры телефона изменились (getStickers - заново).
    void stickersChanged();
    // Сколько участников группы в сети (событие presence с "online").
    void groupOnlineChanged(const QString &chat, int online);

    // ===== ui1 =====
    // Чат LID слит в чат номера (chat_delete с mergedInto): приходит раньше
    // chatDeleted(chat) того же события - открытый чат открывается заново как into.
    void chatMerged(const QString &chat, const QString &into);
    // Событие storage: "full", "corrupt" или "" (снова пишется).
    void storageChanged(const QString &error);
    // ===== /ui1 =====

private:
    // События этапа «действия»: progress, stickers, online у presence.
    void deliverActions(const QString &type, const QJsonObject &e);

    enum LaneId { QueryLane, ActionLane, UploadLane, MediaLane, PrefetchLane, AvatarLane, SendLane, CancelLane,
                  LaneCount };
    typedef std::function<char *(wa_client *, int *)> BufferCall;
    typedef std::function<int (wa_client *)> IntCall;
    typedef std::function<Reply (wa_client *)> Job;

    static Job bufferJob(const BufferCall &call);
    void callBuffer(LaneId lane, QObject *ctx, const ReplyHandler &done, const BufferCall &call);
    void callInt(LaneId lane, QObject *ctx, const ReplyHandler &done, const IntCall &call);
    // alive пуст - задание выполняется всегда. ticket - его можно отозвать,
    // пока оно ждёт очереди (withdrawJob).
    void post(LaneId lane, QObject *ctx, const ReplyHandler &done, const AliveFlag &alive, const Job &job,
              const JobTicket &ticket = JobTicket());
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
