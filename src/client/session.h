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
// запрос (набрали ещё букву) отбрасываются по номеру поколения.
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
// Уведомления о сообщениях решаются здесь (App.OnMessageReceived C#):
// notifyMessage - только для входящего с notify и только если приложение
// не на экране или открыт другой чат (setVisible / setActiveChat задаёт
// app/); заголовок и текст готовы, показ - app/platform/toasts.

#include <QtCore/QObject>
#include <QtCore/QSet>
#include <QtCore/QString>
#include <QtCore/QTimer>

#include "chatlistmodel.h"
#include "contactlistmodel.h"

namespace wa {

class AvatarCache;
class ChatInfoView;
class ChatSession;
class LogView;
class MediaView;
class NewChatView;
class NewGroupView;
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

public:
    enum {
        kHistoryReloadMs = 1500,    // пачки истории - перечитать раз после паузы
        kSlowHintMs = 30000,        // без QR полминуты - почти всегда закрытая сеть
        kMuteHours = 8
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
    bool qrWaiting() const { return qr().isEmpty(); }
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
    ChatSession *openChat(const QString &jid);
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

    // ----- уведомления о сообщениях: что на экране (из app/) -----
    void setVisible(bool visible);
    void setActiveChat(const QString &jid);
    QString activeChat() const { return activeChat_; }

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
    // Входящее, о котором сказать уведомлением: заголовок - чат, текст -
    // «Иван: текст» в группах.
    void notifyMessage(const QString &chat, const QString &title, const QString &text);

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

    void updateTray();
    void setBanner(const QString &text);
    void setLoginStatus(const QString &text);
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
};

} // namespace wa
