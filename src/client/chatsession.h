#pragma once

// Открытый чат - то, к чему привязана страница чата (DataContext ChatPage),
// один объект на одно открытие (Pages/ChatPage.xaml.cs C#-приложения без
// всего, что касается окна).
//
// Создаёт его WaSession::openChat(jid) из кода страницы в OnNavigatedTo, а
// отпускает страница в OnNavigatedFrom: close() и deleteLater(). Общий для
// всего приложения объект ("wa", registerType/registerFactory) сюда не
// годится: у каждого открытия - свой чат, свои таймеры и своя переписка, а
// фабрика моста создаёт объект на каждое обращение и не удаляет до выхода.
//
// Что здесь, а что на странице. Здесь - всё, что можно сказать словами и
// числами: шапка (название прописными, «в сети», «печатает…», «N
// участников»), строка ввода и её «отправить», ответ и правка, подгрузка
// старых, отметка «прочитано», «печатает…» для собеседника, действия над
// сообщениями. На странице - то, что требует XAML: прокрутка, меню, выбор
// реакции, буфер обмена, переходы, панель смайлов.
//
// Прокрутку страница сообщает двумя путями: «близко к концу» спрашивается
// у неё в момент прихода сообщения (setNearEndProbe - как свойство NearEnd в
// C#: значение, запомненное заранее, устарело бы, пока список меряет
// строки), а «у самого верха» она сообщает сама (scrolledNearTop). Просьба
// «прокрутить в конец» - сигнал scrollToEndRequested.
//
// Подгрузка старых, как в C#: страницы по 40 из хранилища ядра; кончилось
// хранилище - просим у телефона (wa_fetch_history), как WhatsApp Web, и ждём
// пачку истории 20 секунд. История приходит пачками без событий на каждое
// сообщение, поэтому после паузы в 1,5 с последняя страница перечитывается,
// если человек внизу. Перечитанная сливается с показанной (а не заменяет её,
// как в C#): уже прочитанные старшие страницы не пропадают и пузыри не
// перестраиваются зря; только если между показанным и пришедшим может
// оказаться дыра (страница целиком новее последнего показанного), список
// читается заново.
//
// «печатает…» собеседнику - не чаще раза в пять секунд, и «пауза» через пять
// секунд тишины; «прочитано» - раз в секунду после последнего входящего, а
// не на каждое.
//
// Действия над сообщениями принимают id сообщения, а не номер строки: номер
// устаревает при вставке строк выше. Неудача - сигнал failed (страница
// показывает диалог), текст - как в C# Say(): «Нет соединения с WhatsApp.»,
// если дело в связи.
//
// Вложения: нажатие - openMedia(id). Документ скачивается и открывается
// системой, место - в картах; фото и видео - сигналы для страницы (она
// открывает PhotoPage / VideoPage, те качают сами), голосовое - сигнал
// voiceRequested: какое играет и на паузе ли, знает проигрыватель страницы,
// а файл для него готовит prepareVoice (WAV для opus - wa_voice_wav, музыка
// как есть). Голосовое - одно за раз: ответ для уже не нужного (нажали
// другое, остановили) не играется (voiceWanted). Фото, когда разрешено
// (настройка autoPhotos), качается само, как только пузырь его показал
// (wantMedia -> wantPhoto), - пузырь тогда перестраивается уже с
// фотографией вместо превью; стикер - так же, но без настройки (wantSticker,
// как в C#). И то и другое - раз за открытие, неудачное - до перезапуска
// (WaSession::photoFailed).
//
// Тип свойства-модели записан без пространства имён (MessageModel *): мост
// ищет тип по строке, которую moc записал как есть.

#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QObject>
#include <QtCore/QSet>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QTimer>

#include <functional>

#include "messagemodel.h"

namespace wa {

class AvatarCache;
class WaClient;
class WaSession;
struct Reply;

class ChatSession : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString jid READ jid CONSTANT)
    // шапка
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(QString subtitle READ subtitle NOTIFY subtitleChanged)
    Q_PROPERTY(QString avatar READ avatar NOTIFY avatarChanged)
    Q_PROPERTY(QString placeholder READ placeholder CONSTANT)
    // переписка
    Q_PROPERTY(MessageModel *messages READ messages CONSTANT)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(bool emptyHint READ emptyHint NOTIFY emptyHintChanged)
    Q_PROPERTY(bool olderShown READ olderShown NOTIFY olderChanged)
    Q_PROPERTY(bool olderBusy READ olderBusy NOTIFY olderChanged)
    Q_PROPERTY(QString olderText READ olderText NOTIFY olderChanged)
    // строка ввода
    Q_PROPERTY(bool readOnly READ readOnly NOTIFY readOnlyChanged)
    Q_PROPERTY(QString draft READ draft WRITE setDraft NOTIFY draftChanged)
    Q_PROPERTY(bool canSend READ canSend NOTIFY canSendChanged)
    Q_PROPERTY(bool replying READ replying NOTIFY replyChanged)
    Q_PROPERTY(QString replyTitle READ replyTitle NOTIFY replyChanged)
    Q_PROPERTY(QString replyText READ replyText NOTIFY replyChanged)
    Q_PROPERTY(QStringList emoji READ emoji CONSTANT)

public:
    enum {
        kPageSize = 40,             // страница переписки из хранилища ядра
        kPauseTypingMs = 5000,      // «печатает…» не чаще и «пауза» после
        kHistoryReloadMs = 1500,    // пачки истории - перечитать после паузы
        kMarkReadMs = 1000,         // «прочитано» - раз в секунду
        kPhoneTimeoutMs = 20000     // телефон не ответил на просьбу о старых
    };

    ChatSession(WaSession *session, const QString &jid, QObject *parent = nullptr);
    ~ChatSession();

    // Шапка, последняя страница, «прочитано», присутствие или состав группы.
    void open();
    // Страница уходит: таймеры - стоп, собеседнику - «пауза», если печатали.
    void close();

    QString jid() const { return jid_; }
    bool isGroup() const { return group_; }
    QString title() const { return title_; }
    QString subtitle() const { return subtitle_; }
    QString avatar() const { return avatar_; }
    QString placeholder() const;
    MessageModel *messages() const { return messages_; }
    bool loading() const { return loadingCount_ > 0; }
    bool emptyHint() const { return emptyHint_; }
    bool olderShown() const { return olderShown_; }
    bool olderBusy() const { return olderBusy_; }
    QString olderText() const { return olderText_; }
    bool readOnly() const { return readOnly_; }
    QString draft() const { return draft_; }
    void setDraft(const QString &value);
    bool canSend() const;
    bool replying() const { return replying_; }
    QString replyTitle() const { return replyTitle_; }
    QString replyText() const { return replyText_; }
    QStringList emoji() const;
    // Шесть быстрых реакций меню сообщения.
    static QStringList quickReactions();

    Q_INVOKABLE void send();
    Q_INVOKABLE void cancelReply();

    // ----- для кода страницы -----

    // «Близко к концу» (в пределах 200 точек) - спрашивается в момент нужды.
    void setNearEndProbe(const std::function<bool ()> &probe);
    // Прокрутили к самому верху (ближе 120 точек): старшие из хранилища, а
    // когда они кончились и палец отпущен - у телефона.
    void scrolledNearTop(bool intermediate);
    void loadOlder();
    void askPhone();

    void startReply(const QString &id);
    void startEdit(const QString &id);
    // Реакция; та же, что уже стоит, - снять.
    void react(const QString &id, const QString &emoji);
    void deleteMessage(const QString &id, bool forEveryone);
    QString textOf(const QString &id) const;

    // Нажали на вложение.
    void openMedia(const QString &id);
    // Пузырь показал фото или стикер без файла (по виду - одно из двух ниже).
    void wantMedia(const QString &id);
    // Фото без файла: скачать, если так настроено.
    void wantPhoto(const QString &id);
    // Стикер без файла: скачать, если есть связь.
    void wantSticker(const QString &id);

    // Голосовое для проигрывателя страницы: файл - сигналом voiceReady.
    void prepareVoice(const QString &id);
    // Голосовое, которое ждут (prepareVoice), или пусто.
    QString voiceWanted() const { return voiceWanted_; }
    // Проигрыватель остановлен: ждать больше нечего.
    void voiceStopped();
    // Opus (голосовое или ogg) - играется через WAV.
    static bool isOpus(const MessageRow &m);

Q_SIGNALS:
    void titleChanged();
    void subtitleChanged();
    void avatarChanged();
    void loadingChanged();
    void emptyHintChanged();
    void olderChanged();
    void readOnlyChanged();
    void draftChanged();
    void canSendChanged();
    void replyChanged();

    // Для страницы.
    void scrollToEndRequested();
    void failed(const QString &title, const QString &text);
    // Вложения, которые открывает страница: просмотр фото и видео, нажатие
    // на голосовое (играть / пауза - решает её проигрыватель).
    void photoRequested(const QString &id);
    void videoRequested(const QString &id);
    void voiceRequested(const QString &id);
    // Файл голосового готов: mime - "audio/wav" для opus, иначе пусто
    // (тип файла скажет система).
    void voiceReady(const QString &id, const QString &path, const QString &mime);
    void documentReady(const QString &path);
    void mapRequested(double lat, double lon, const QString &name);

private:
    void loadHeader();
    void loadGroup();
    void loadLatest(bool merge);
    void applyLatest(const QJsonArray &page, bool merge);
    void scrollToEnd();

    void onMessage(const QString &chat, const QJsonObject &message);
    void onMessageUpdated(const QString &chat, const QJsonObject &message);
    void onMessageDeleted(const QString &chat, const QString &id);
    void onPresence(const QString &chat, const QJsonArray &presences);
    void onChat(const QJsonObject &chat);
    void onState();
    void onHistory();
    void onAvatar(const QString &jid);

    void updateSubtitle();
    void setTitle(const QString &title);
    void setReadOnly(bool value);
    void setEmptyHint(bool value);
    void setOlder(bool shown, bool busy, const QString &text);
    void beginLoading();
    void endLoading();
    void setSending(bool value);
    void closeReply();
    void updateCanSend();
    void downloadMedia(const QString &id, const std::function<void (const QString &path)> &done,
                       const QString &failure);
    void presence(const QString &state);
    void say(const QString &what, const Reply &reply);
    bool nearEnd() const;

    WaSession *session_;
    WaClient *client_;
    AvatarCache *avatars_;
    MessageModel *messages_;
    QString jid_;
    bool group_;

    QString title_;
    QString subtitle_;
    QString avatar_;
    QString presence_;          // «в сети», «печатает…» или пусто
    int participants_;
    bool readOnly_;
    bool emptyHint_;
    int loadingCount_;

    bool loadingOlder_;
    bool noMoreOlder_;
    bool askedPhone_;
    bool olderShown_;
    bool olderBusy_;
    QString olderText_;
    int generation_;            // номер чтения последней страницы

    QString draft_;
    bool sending_;
    QString replyToId_;
    QString editingId_;
    bool replying_;
    QString replyTitle_;
    QString replyText_;
    qint64 lastComposingMs_;    // 0 - «печатает…» не отправляли
    QSet<QString> photosAsked_;
    QSet<QString> stickersAsked_;
    QString voiceWanted_;

    std::function<bool ()> nearEndProbe_;
    QTimer pauseTyping_;
    QTimer historyReload_;
    QTimer markRead_;
    QTimer phoneTimeout_;
    bool closed_;
};

} // namespace wa
