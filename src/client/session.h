#pragma once

// WaSession - то, к чему привязываются страницы входа и главная: контекст
// "wa" (q:Q.Context="wa"), один на приложение.
//
// Собирает в одном месте то, что в C#-приложении было размазано по
// страницам и статическим классам: состояние соединения и его тексты
// (MainPage.OnState / ClosedText, Ui/SystemTray.cs, LoginPage.OnState), QR и
// код привязки, списки чатов, архива и контактов, поиск, отметку «ждут
// ответа». Страницы теперь только показывают: тексты готовы здесь, по-русски
// и целиком (привязки WP8.1 не умеют ни преобразователей формата, ни Run).
//
// Модели живут всё время работы, а не пока открыта главная, и правятся
// событиями ядра всегда: в C# страница отписывалась, уходя в чат, и потому
// перечитывала список при каждом возвращении; здесь перечитывание - только
// после пачек истории (раз в 1,5 с) и при открытии соединения (у ядра нет
// «изменений с такого-то места», так что после переподключения проще
// перечитать).
//
// Поиск - по тому списку, что открыт (вкладка tab): чатам и архиву или
// контактам. Пока строка поиска не пуста, события "chat" список не правят -
// он показывает выборку, а не всё (так было и в C#). Ответы на устаревший
// запрос (набрали ещё букву) отбрасываются по номеру поколения. Решения же
// (уведомление, «прочитан») - по последней строке каждого чата, что пришла
// от ядра (known_: и событием, и перечитыванием), а не по выборке: во время
// поиска строки выборки замирают, а чатов вне её в списке нет вовсе.
//
// Команды строк (закрепить, в архив, прочитано, звук, удалить) принимают jid,
// а не номер строки: {Binding row} не обновляется при вставке строк выше, и
// команда ушла бы не тому чату. Удаление спрашивает подтверждения на
// странице, до вызова. Неудача любой команды - сигнал failed для app/.
//
// app/ задаёт до start() то, что знает только WinRT (LocalState, версию
// пакета, телефон это или нет) и регистрирует объект для XAML.
//
// Открытый чат - свой объект на каждое открытие (ChatSession, DataContext
// страницы чата): openChat() создаёт его, страница отпускает. Какой чат на
// экране, сессии говорит app/ по навигации Frame (setActiveChat ниже), а не
// эти объекты: уведомление о сообщении в чат, который и так открыт, не нужно.
//
// Типы свойств-моделей записаны без пространства имён (ChatListModel *):
// мост ищет тип по строке, которую moc записал как есть.
//
// Страницы со своим состоянием (настройки, сведения о чате, новый чат,
// новая группа, журнал, просмотр фото и видео) получают свой объект из
// create*View(): он ребёнок сессии (умрёт с ней, если страница не успела),
// страница ставит его DataContext'ом (qx::wrap) в OnNavigatedTo и отпускает
// deleteLater в OnNavigatedFrom.
//
// Уведомления о сообщениях решаются здесь (App.OnMessageReceived C#, правила -
// как у Sup, notify/alerts.cpp): notifyMessage - только для живого входящего
// (notify от ядра: не своё, не история), не для чата без звука или в архиве,
// не для служебной строки (кроме пропущенного звонка) и не для чата, что
// открыт перед глазами, пока приложение впереди (foreground: окно видно И
// активно - setVisible / setActive / setActiveChat задаёт app/). Решение - не
// сразу, а через kNotifyDelayMs: ядро шлёт событие сообщения раньше события
// его чата, а разархивирование новым сообщением приходит ещё следом - к этому
// времени строка чата уже свежая (архив, без звука, число непрочитанных,
// название с именем из WhatsApp для нового собеседника). Сообщения одного чата
// за это время - одно уведомление, с числом непрочитанных в заголовке.
// «Последнее - своё» глушит, только если своё новее: ответили после этого
// сообщения (с телефона, пока решали или пока нас не было). Своё, что было
// последним и до него, - не ответ: пропущенный звонок последним в хранилище
// не становится, а написанное собеседником раньше нашего ответа может дойти
// только теперь.
// Уведомление чата убирается (notificationCleared), когда его прочитали здесь
// или на телефоне (непрочитанных стало 0), все - при выходе и отвязке
// (notificationsCleared). Показ и уборка - app/platform/toasts.
//
// Впереди ли приложение (foreground), знают и другие: ядро - «в сети» только
// тогда (WaClient::setForeground, вместе с настройкой «показывать в сети»; Sup:
// вечно «в сети» связанное устройство глушит уведомления на самом телефоне),
// чат - «прочитано» только тогда (foregroundChanged).
//
// «печатает…» в списке гаснет само через kTypingTimeoutMs, если «пауза» не
// пришла (WhatsApp так и делает: собеседник ушёл из сети), и сразу - с его
// сообщением; в группе - по каждому участнику отдельно: «пауза» одного не
// гасит другого.
//
// Отвязали (logged_out): тексты входа - по причине (401 - на телефоне, 403 -
// WhatsApp отказал, 411/419 - сессия недействительна, свой выход), списки и
// отметки старой учётной записи уходят из памяти сразу, а не с новым входом.
// Причина держится первой строкой статуса входа (ядро сразу же соединяется
// снова, и «соединение…» стёрло бы её мгновенно): пока первый новый код
// пробыл на экране kLoginReasonMs или пока человек сам что-то не сделал
// (код по номеру, нажатие на QR).
//
// ui1: плашка хранилища (событие storage ядра: full - память заполнена,
// события ждут места; corrupt - store.db испорчена; "" - снова пишется,
// плашка уходит). Недавние поиски по сообщениям (Sup SearchModel::history,
// QSettings search/history - у нас settings.ini, searchHistory): страница
// поиска (SearchView) запоминает отправленный запрос и тот, по которому
// открыли найденное. Неудача фото забывается нажатием «повторить»
// (clearPhotoFailed).

#include <QtCore/QHash>
#include <QtCore/QJsonObject>
#include <QtCore/QObject>
#include <QtCore/QSet>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QTimer>

#include "chatlistmodel.h"
#include "contactlistmodel.h"

namespace wa {

class AvatarCache;
class ChatInfoView;
class ChatMediaView;
class ChatSession;
class LogView;
class MediaView;
class MessageInfoView;
class SearchView;
class NewChatView;
class NewGroupView;
class ProfileView;
class Settings;
class SettingsView;
class WaClient;

class WaSession : public QObject
{
    Q_OBJECT
    // соединение
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool connected READ connected NOTIFY stateChanged)
    Q_PROPERTY(QString banner READ banner NOTIFY bannerChanged)
    Q_PROPERTY(QString trayText READ trayText NOTIFY trayChanged)
    Q_PROPERTY(double trayProgress READ trayProgress NOTIFY trayChanged)
    // вход
    Q_PROPERTY(QString qr READ qr NOTIFY qrChanged)
    Q_PROPERTY(bool qrWaiting READ qrWaiting NOTIFY qrChanged)
    Q_PROPERTY(QString loginStatus READ loginStatus NOTIFY loginStatusChanged)
    Q_PROPERTY(bool networkHint READ networkHint NOTIFY networkHintChanged)
    Q_PROPERTY(QString pairingPhone READ pairingPhone WRITE setPairingPhone NOTIFY pairingPhoneChanged)
    Q_PROPERTY(QString pairingCode READ pairingCode NOTIFY pairingCodeChanged)
    Q_PROPERTY(bool canRequestCode READ canRequestCode NOTIFY canRequestCodeChanged)
    // главная
    Q_PROPERTY(QString unreadMark READ unreadMark NOTIFY unreadMarkChanged)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY searchChanged)
    Q_PROPERTY(int tab READ tab WRITE setTab NOTIFY tabChanged)
    Q_PROPERTY(bool chatsHint READ chatsHint NOTIFY hintsChanged)
    Q_PROPERTY(bool contactsHint READ contactsHint NOTIFY hintsChanged)
    Q_PROPERTY(ChatListModel *chats READ chats CONSTANT)
    Q_PROPERTY(ChatListModel *archived READ archived CONSTANT)
    Q_PROPERTY(ContactListModel *contacts READ contacts CONSTANT)
    // своя учётная запись, версии
    Q_PROPERTY(QString meName READ meName NOTIFY meChanged)
    Q_PROPERTY(QString mePhone READ mePhone NOTIFY meChanged)
    Q_PROPERTY(QString coreVersion READ coreVersion CONSTANT)
    Q_PROPERTY(QString appVersion READ appVersion CONSTANT)
    Q_PROPERTY(QString versionText READ versionText CONSTANT)
    // ===== ui1 =====
    // Плашка хранилища: память заполнена / store.db испорчена; пусто - нет.
    Q_PROPERTY(QString storageText READ storageText NOTIFY storageChanged)
    // Поиск по сообщениям из чатов: «найти «…» в сообщениях».
    Q_PROPERTY(QString searchMessagesText READ searchMessagesText NOTIFY searchChanged)
    // ===== /ui1 =====

public:
    enum {
        kHistoryReloadMs = 1500,    // пачки истории - перечитать раз после паузы
        kSlowHintMs = 30000,        // без QR полминуты - почти всегда закрытая сеть
        kMuteHours = 8,
        kTypingTimeoutMs = 25000,   // «печатает…» без «паузы» - столько (как у WhatsApp)
        kTypingSweepMs = 5000,      // как часто снимать устаревшие «печатает…»
        kNotifyDelayMs = 400,       // уведомление - когда строка чата уже свежая
        kLoginReasonMs = 60000      // причина отвязки на входе - пока живёт первый код
    };
    enum Tab { ChatsTab = 0, ContactsTab = 1, ArchiveTab = 2 };

    explicit WaSession(QObject *parent = nullptr);
    ~WaSession();

    // ----- до start(), из app/ -----
    void setLocalFolder(const QString &path);       // LocalState
    void setAppVersion(const QString &version);     // «a.b.c.d»
    // Телефон 8.1: «соединение…» и загрузка истории - в системной строке, а
    // не плашкой на странице (Ui/SystemTray.cs).
    void setPhone(bool phone);
    Settings *settings() const { return settings_; }

    // Завести ядро и начать соединение. false - не вышло (startError()).
    bool start();
    QString startError() const { return startError_; }
    bool registered() const;
    WaClient *client() const { return client_; }
    AvatarCache *avatars() const { return avatars_; }

    // ----- свойства -----
    QString state() const;
    bool connected() const;
    QString banner() const { return banner_; }
    QString trayText() const { return trayText_; }
    double trayProgress() const { return trayProgress_; }
    QString qr() const;
    // Кода нет, но он будет (крутится кольцо); «закрыто» - не будет, пока не нажмут.
    bool qrWaiting() const;
    QString loginStatus() const { return loginStatus_; }
    bool networkHint() const { return networkHint_; }
    QString pairingPhone() const { return pairingPhone_; }
    void setPairingPhone(const QString &value);
    QString pairingCode() const { return pairingCode_; }
    bool canRequestCode() const;
    QString unreadMark() const { return unreadMark_; }
    QString search() const { return search_; }
    void setSearch(const QString &value);
    int tab() const { return tab_; }
    void setTab(int value);
    bool chatsHint() const;
    bool contactsHint() const;
    ChatListModel *chats() const { return chats_; }
    ChatListModel *archived() const { return archived_; }
    ContactListModel *contacts() const { return contacts_; }
    QString meName() const { return meName_; }
    QString mePhone() const { return mePhone_; }
    QString coreVersion() const;
    QString appVersion() const { return appVersion_; }
    // «версия a.b.c» - четвёртое число (номер сборки) снаружи не нужно.
    QString versionText() const;

    // ----- для страниц -----
    QString chatTitle(const QString &jid) const;
    const ChatRow *findChat(const QString &jid) const;
    bool chatPinned(const QString &jid) const;
    bool chatArchived(const QString &jid) const;
    bool chatUnread(const QString &jid) const;
    bool chatMuted(const QString &jid) const;
    // Страница входа показана: через 30 с без QR - подсказка про прокси.
    void loginShown();
    void reloadChats();
    // Чат для страницы чата; отпускает её код (close() и deleteLater()).
    // Чат LID, слитый в номер, открывается номером (chatFor).
    ChatSession *openChat(const QString &jid);
    // ui1: чат, которым стал jid (LID, слитый в номер: WaClient::chatMerged),
    // или сам jid. Страницы, оставшиеся в «назад» с LID (сведения, фото,
    // медиа чата над чатом LID), при возврате открывают номер, а не пустой
    // чат с цифрами LID.
    QString chatFor(const QString &jid) const;
    // Фото, которое само не скачалось (старое: с CDN удалено, телефон заново
    // не выложил), до перезапуска само больше не качается - иначе каждый
    // вход в чат снова просит телефон о каждом. Нажатие на фото - пробует.
    bool photoFailed(const QString &chat, const QString &id) const;
    void notePhotoFailed(const QString &chat, const QString &id);
    // Неудача, которую некому показать: страница, начавшая дело, уже ушла
    // (закрытый чат доотправлял текст или вложение). Сигнал failed - app/
    // покажет диалог, как статический Say() C#. В журнал пишет звавший.
    void showFailure(const QString &title, const QString &text);

    // ----- объекты страниц (DataContext; страница отпускает deleteLater) -----
    SettingsView *createSettingsView();
    ChatInfoView *createChatInfoView(const QString &jid);
    NewChatView *createNewChatView();
    NewGroupView *createNewGroupView();
    LogView *createLogView();
    // Фото или видео сообщения на весь экран (PhotoPage, VideoPage).
    MediaView *createMediaView(const QString &chat, const QString &id);
    // ===== ui1 =====
    // Сведения о своём сообщении в группе: кто получил и прочитал.
    MessageInfoView *createMessageInfoView(const QString &chat, const QString &id);
    // Поиск по сообщениям (MessageSearchPage), query - с чего начать.
    SearchView *createSearchView(const QString &query);
    // Медиа, документы, ссылки и аудио чата (ChatMediaPage).
    ChatMediaView *createChatMediaView(const QString &chat);
    // ===== /ui1 =====
    // ui2: свой профиль - имя, сведения, фото (ProfilePage).
    ProfileView *createProfileView();

    // ----- что на экране (из app/): уведомления, «в сети», «прочитано» -----
    // Окно видно (VisibilityChanged) и активно (Activated: на столе окно
    // может быть видно, но позади других).
    void setVisible(bool visible);
    void setActive(bool active);
    // Приложение впереди: видно и активно.
    bool foreground() const { return visible_ && active_; }
    // Чат на экране - параметр перехода страницы чата как есть: «jid» или
    // «jid\nid» (открыт у сообщения); запоминается сам чат (и LID, слитый в
    // номер, - номером), иначе чат перед глазами не узнавался бы.
    void setActiveChat(const QString &parameter);
    QString activeChat() const { return activeChat_; }
    // Ядру - впереди ли приложение и можно ли показывать «в сети» (после
    // смены настройки - сразу).
    void applyPresence();
    // Сеть вернулась, приложение проснулось: ждущий повтора - сейчас
    // (а «закрыто» - нет: 440 так и ждёт нажатия).
    void networkUp();
    // Чат прочитан здесь (ядро ответило на «прочитано»): его уведомление - прочь.
    void chatRead(const QString &jid);
    // Для тестов: сроки «печатает…», отсрочки уведомления и причины отвязки.
    void setTypingTimeout(int ms);
    void setNotifyDelay(int ms);
    void setLoginReasonHold(int ms);

    // ===== ui1 =====
    // Нажали «повторить» на фото или стикере: прошлая неудача - не в счёт.
    void clearPhotoFailed(const QString &chat, const QString &id);
    QString storageText() const { return storageText_; }
    QString searchMessagesText() const;
    // Недавние поиски по сообщениям (Sup SearchModel::history): новые первыми,
    // не больше kSearchHistory, без повторов, текст - сжатый (simplified).
    QStringList searchHistory() const;
    void rememberSearch(const QString &query);
    void clearSearchHistory();
    enum { kSearchHistory = 10 };
    // ===== /ui1 =====

    Q_INVOKABLE void reconnectNow();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void requestCode();
    Q_INVOKABLE void loadContacts();
    Q_INVOKABLE void closeSearch();
    Q_INVOKABLE void pin(const QString &jid);
    Q_INVOKABLE void archive(const QString &jid);
    Q_INVOKABLE void toggleRead(const QString &jid);
    Q_INVOKABLE void toggleMute(const QString &jid);
    Q_INVOKABLE void deleteChat(const QString &jid);
    Q_INVOKABLE void logout();

Q_SIGNALS:
    void stateChanged();
    void bannerChanged();
    void trayChanged();
    void qrChanged();
    void loginStatusChanged();
    void networkHintChanged();
    void pairingPhoneChanged();
    void pairingCodeChanged();
    void canRequestCodeChanged();
    void unreadMarkChanged();
    void searchChanged();
    void tabChanged();
    void hintsChanged();
    void meChanged();

    // Для app/: навигация и сообщения об ошибках.
    void opened();                  // соединение открыто (вход завершён)
    void loggedOut();               // устройство отвязали: снова вход
    void failed(const QString &title, const QString &text);
    // Входящее, о котором сказать уведомлением: заголовок - чат (и «(3)»,
    // если непрочитанных больше одного), текст - «Иван: текст» в группах.
    void notifyMessage(const QString &chat, const QString &title, const QString &text);
    // Уведомление чата больше не нужно (прочитан здесь или на телефоне) /
    // все (выход, отвязка).
    void notificationCleared(const QString &chat);
    void notificationsCleared();
    // Впереди ли приложение - сменилось (окно спрятали, увели фокус, вернули).
    void foregroundChanged(bool foreground);

    // ===== ui1 =====
    void storageChanged();
    void searchHistoryChanged();
    // ===== /ui1 =====

private:
    void onState(const QString &state);
    void onQr(const QString &code);
    void onMe();
    void onChat(const QJsonObject &chat);
    void onChatDeleted(const QString &jid);
    void onPresence(const QString &chat, const QJsonArray &presences);
    void onHistory(const QJsonObject &history);
    void onAvatar(const QString &jid);
    void onBatch();
    void onMessage(const QString &chat, const QJsonObject &message, bool notify);

    void onLoggedOut();
    void setForegroundParts(bool visible, bool active);
    // «печатает…» списка: участник chat/who начал или перестал; строки - заново.
    void setTyping(const QString &chat, const QString &who, const QString &text);
    void updateTyping(const QString &chat);
    void sweepTyping();
    void clearTyping();
    // Уведомления: отложенные до свежей строки чата, их показ и уборка.
    void flushNotifications();
    void clearNotification(const QString &chat);
    QString notificationBody(const QString &chat, const QJsonObject &message) const;
    // Непрочитанных у чата стало 0 (из >0): его уведомление - прочь.
    void noteUnread(const QString &jid, int before, int now);
    // Последняя строка чата от ядра (known_), иначе - из списков.
    const ChatRow *knownChat(const QString &jid) const;

    void updateTray();
    void setBanner(const QString &text);
    void setLoginStatus(const QString &text);
    // Статус входа; пока держится причина отвязки - под ней.
    void setLoginLine(const QString &text);
    void dropLoginReason();
    void setNetworkHint(bool on);
    void updateUnreadMark();
    void updateHints();
    void modify(const QString &jid, const QString &key, const QJsonValue &value);
    void report(const QString &what, const QString &error);
    QString trimmedSearch() const { return search_.trimmed(); }
    QString errorSuffix() const;

    QString localFolder_;
    QString appVersion_;
    bool phone_;
    Settings *settings_;
    WaClient *client_;
    AvatarCache *avatars_;
    ChatListModel *chats_;
    ChatListModel *archived_;
    ContactListModel *contacts_;
    QTimer historyReload_;
    QTimer slowHint_;
    QString startError_;

    QString banner_;
    QString trayText_;
    double trayProgress_;
    int historyProgress_;
    QString loginStatus_;
    QString loginLine_;             // статус входа без причины отвязки
    QString loginReason_;           // почему отвязали; пусто - уже не держим
    QTimer loginReasonHold_;
    bool networkHint_;
    QString pairingPhone_;
    QString pairingCode_;
    bool codeBusy_;
    QString unreadMark_;
    QString search_;
    int tab_;
    int chatsGeneration_;
    int contactsGeneration_;
    bool chatsLoaded_;
    bool contactsLoaded_;
    bool contactsStale_;
    bool lastChatsHint_;
    bool lastContactsHint_;
    QString meName_;
    QString mePhone_;
    bool visible_;
    QString activeChat_;
    QSet<QString> photosFailed_;    // chat + '\n' + id

    // впереди ли приложение
    bool active_;
    bool lastForeground_;
    // «печатает…» списка: чат -> участник -> текст и когда пришло
    struct Typing {
        QString text;
        qint64 since;
        Typing() : since(0) {}
    };
    QHash<QString, QHash<QString, Typing> > typing_;
    QTimer typingSweep_;
    int typingTimeoutMs_;
    // уведомления: чат -> последнее входящее с notify и сколько их пришло
    struct PendingNotify {
        QJsonObject message;
        int count;
        QString lastIdBefore;       // последнее в чате, когда пришло первое из них
        PendingNotify() : count(0) {}
    };
    QHash<QString, PendingNotify> pendingNotify_;
    QStringList pendingOrder_;
    QTimer notifyTimer_;
    QSet<QString> notified_;        // чаты, у которых может висеть уведомление
    // jid -> последняя строка чата от ядра, и во время поиска (см. выше)
    QHash<QString, ChatRow> known_;

    // ===== ui1 =====
    void onStorage(const QString &error);
    QString storageText_;
    QHash<QString, QString> merged_;    // чат LID -> номер, в который слит
    // ===== /ui1 =====
};

} // namespace wa
