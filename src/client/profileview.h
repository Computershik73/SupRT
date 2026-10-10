#pragma once

// Свой профиль (ui2, перенос из Sup: MyProfilePage.qml, ControlClient::
// updateProfile, Messenger::updateProfile): DataContext ProfilePage, свой на
// каждое открытие (WaSession::createProfileView; страница отпускает его
// deleteLater). Открывается из меню главной («профиль») и из блока «учётная
// запись» настроек.
//
// Что показывается и откуда:
//   * фото - большое (wa_profile_picture full): сразу сохранённое
//     (WA_PIC_CACHED), потом свежее; ядро держит его в одном файле, поэтому
//     перекачанное (файл переписан с прошлого показа - и между открытиями
//     страницы) выбрасывается из кэша загрузчика (AvatarCache::showFull) и
//     ставится заново; нет - буквы на сером (и прежнее - из кэша загрузчика);
//   * имя - из своей учётной записи (wa_get_me, событие me);
//   * «сведения» - сначала сохранённые в своей карточке (wa_get_contact
//     status), потом с WhatsApp (wa_get_about: текст и когда задан -
//     «изменено 12 марта 2026»); без связи - когда она появится;
//   * номер.
//
// Менять - только по действию человека, никогда само (правило переноса):
//   * имя и «сведения» - поля-черновики (TextBox, TwoWay) и «сохранить» на
//     нижней панели (canSave: что-то изменилось, имя не пустое, ничего не в
//     пути). Изменилось - черновик не равен показанному в поле как есть
//     (nameEdited, aboutEdited): сохранённое на телефоне с пробелом на конце
//     или длиннее предела - не изменение, «сохранить» от него не включается,
//     и нетронутое поле не уходит вместе с другим и не режется. Уходит только
//     изменённое, каждое своим wa_update_profile ({"name"} / {"about"}), без
//     пробелов по краям; имя - не длиннее kNameMax (25, как WhatsApp),
//     «сведения» - kAboutMax (139), «осталось N» под полем; лишнее режется по
//     границе знака (смайл не рвётся пополам). Поле, которого человек не
//     трогал, следует за свежими данными (событие me, ответ wa_get_about);
//     тронутое - нет;
//   * фото - нажатие на него, меню страницы: «изменить фото» (страница
//     выбирает JPEG/PNG, копирует в папку исходящих и отдаёт setPhoto:
//     {"photo":путь}, BaileysCPP обрежет по центру до 640×640; копия
//     удаляется после ответа), «посмотреть» (PhotoPage, один файл),
//     «удалить фото» (страница спрашивает подтверждения: {"removePhoto":true}).
//     Ядро после фото шлёт avatar с нашим jid - фото перечитывается.
// Пока изменение в пути - busy (кольцо и что идёт: «сохранение…», «фото
// загружается…»); неудача - alert: «Нет соединения с WhatsApp.», если дело в
// связи (ядро меняет профиль только при связи), иначе - как сказало ядро;
// черновик остаётся.
//
// Вызовы - wa_update_profile в очереди выгрузок WaClient (фото уходит на
// сервер внутри вызова), чтения - в своих очередях (хранилище, аватарки).

#include <QtCore/QDateTime>
#include <QtCore/QJsonObject>
#include <QtCore/QObject>
#include <QtCore/QString>

#include <functional>

namespace wa {

class WaSession;
struct Reply;

class ProfileView : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString title READ title NOTIFY profileChanged)
    Q_PROPERTY(QString initials READ initials NOTIFY profileChanged)
    Q_PROPERTY(QString phone READ phone NOTIFY profileChanged)
    Q_PROPERTY(QString photo READ photo NOTIFY photoChanged)
    Q_PROPERTY(bool hasPhoto READ hasPhoto NOTIFY photoChanged)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY nameChanged)
    Q_PROPERTY(QString about READ about WRITE setAbout NOTIFY aboutChanged)
    Q_PROPERTY(QString aboutLeft READ aboutLeft NOTIFY aboutChanged)
    Q_PROPERTY(QString aboutDate READ aboutDate NOTIFY aboutDateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString busyText READ busyText NOTIFY busyChanged)
    Q_PROPERTY(bool canSave READ canSave NOTIFY canSaveChanged)

public:
    // WhatsApp: имя - 25 знаков, «сведения» - 139 (Sup MyProfilePage).
    enum { kNameMax = 25, kAboutMax = 139 };

    explicit ProfileView(WaSession *session, QObject *parent = nullptr);

    // Что на фото: имя, а пока его нет - номер.
    QString title() const;
    QString initials() const;
    QString phone() const { return phone_; }
    QString photo() const { return photo_; }
    bool hasPhoto() const { return !photo_.isEmpty(); }
    QString name() const { return name_; }
    void setName(const QString &value);
    QString about() const { return about_; }
    void setAbout(const QString &value);
    QString aboutLeft() const;
    QString aboutDate() const;
    bool busy() const { return pending_ > 0; }
    QString busyText() const { return busy() ? busyText_ : QString(); }
    bool canSave() const;

    // Сохранить изменённое (имя, «сведения»): только по нажатию.
    Q_INVOKABLE void save();
    // Новое фото: копия в папке исходящих (страница уже выбрала и скопировала).
    void setPhoto(const QString &path);
    // Убрать фото: страница уже спросила подтверждения.
    void removePhoto();

    // Для тестов и страницы: свой jid ("" - учётной записи нет).
    QString jid() const { return jid_; }

Q_SIGNALS:
    void profileChanged();
    void photoChanged();
    void nameChanged();
    void aboutChanged();
    void aboutDateChanged();
    void busyChanged();
    void canSaveChanged();
    // Для страницы: показать сообщение (MessageDialog).
    void alert(const QString &title, const QString &text);

private:
    // Черновик, каким он уйдёт: без пробелов по краям, не длиннее max -
    // по границе знака (суррогатная пара не режется).
    static QString outgoing(const QString &draft, int max);
    bool nameEdited() const;
    bool aboutEdited() const;
    void onMe();
    void loadAbout();
    void loadPhoto();
    void reloadPhoto();
    void showPhoto(const QString &path);
    void setSavedAbout(const QString &text, qint64 setAt);
    // Изменение ушло в ядро / вернулось.
    void begin(const QString &what);
    void end();
    void fail(const QString &title, const Reply &r);
    // Изменение - ядру. Ответ приходит и после ухода страницы (тогда
    // неудача - диалогом приложения, WaSession::showFailure); done - только
    // пока фасад жив. cleanup - всегда (копия фото в папке исходящих).
    void update(const QJsonObject &request, const QString &what, const QString &failure,
                const std::function<void ()> &done, const std::function<void ()> &cleanup);

    WaSession *session_;
    QString jid_;
    QString phone_;
    QString savedName_;         // имя, как его знает WhatsApp
    QString name_;              // черновик поля
    QString savedAbout_;
    QString about_;
    qint64 aboutSetAt_;         // unix-секунды; 0 - не знаем
    bool aboutAsked_;
    bool aboutFresh_;           // ответ wa_get_about был: сохранённое не ставим
    QString photo_;
    bool freshPhoto_;           // обычный запрос большой картинки ответил
    int photoGeneration_;       // номер последнего чтения фото
    int pending_;
    QString busyText_;
};

} // namespace wa
