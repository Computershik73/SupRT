// Свой профиль (ui2, перенос из Sup: MyProfilePage.qml, ControlClient::
// updateProfile) - client/profileview против поддельного ядра:
//   * что показывается: имя и номер своей учётной записи, «сведения» -
//     сразу сохранённые в своей карточке, потом с WhatsApp с датой (без связи
//     - когда она появится), фото - сразу сохранённое, потом свежее;
//   * само ничего не меняет: ни открытие, ни события не зовут
//     wa_update_profile;
//   * «сохранить» - только изменившееся, каждое своим запросом ({"name"} /
//     {"about"}), имя не пустое и не длиннее 25, «сведения» - 139, «осталось
//     N»; пока запрос в пути - busy и сохранить нельзя; неудача - сообщение
//     («Нет соединения с WhatsApp.», если дело в связи), черновик остаётся;
//   * поле, которого не трогали, следует за свежими данными, тронутое - нет;
//   * фото: {"photo":путь}, копия удаляется после ответа, фото перечитывается
//     (и по событию avatar своего jid); «удалить» - {"removePhoto":true}.
// Ревью ui2: имя и «сведения», заданные на телефоне с пробелами по краям или
// длиннее пределов (смайлы - две единицы UTF-16), - не изменение: «сохранить»
// выключено, правка другого поля уходит одна, нетронутое не режется; лишнее
// тронутого режется по границе знака; свежий ответ «фото нет» - буквы и
// прочь из кэша картинок; фото сменили, пока страницы не было, - старое
// выброшено из кэша картинок.

#include <QtTest/QtTest>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>

#include "avatarcache.h"
#include "json/jsonread.h"
#include "log/log.h"
#include "profileview.h"
#include "session.h"
#include "support/fake.h"
#include "support/testutil.h"
#include "text/formats.h"
#include "wa/coreapi.h"
#include "wa/waclient.h"

using namespace wa;

namespace {

const char kMe[] = "79000000001@s.whatsapp.net";

QString me()
{
    return QLatin1String(kMe);
}

// Смайл U+1F600: две единицы UTF-16 (суррогатная пара).
QString smile()
{
    return QString(QChar(0xD83D)) + QChar(0xDE00);
}

} // namespace

class TestProfileView : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void showsAccount();
    void aboutAndPhotoFromCore();
    void nothingChangesByItself();
    void savesOnlyWhatChanged();
    void limits();
    void busyUntilAnswered();
    void failureKeepsDraft();
    void untouchedFollowsFresh();
    void changePhoto();
    void removePhoto();
    void photoOutlivesPage();
    // ревью ui2
    void untouchedNotSent();
    void cutAtCharacterBoundary();
    void photoGoneDropsCache();
    void photoChangedWhileAway();

private:
    void push(const QJsonObject &event);
    void setMe(const QString &name);
    QJsonObject updateRequest(int i) const;

    QScopedPointer<QTemporaryDir> dir_;
    QScopedPointer<WaSession> session_;
};

void TestProfileView::initTestCase()
{
    QString error;
    QVERIFY2(loadCore(&error), qPrintable(error));
}

void TestProfileView::init()
{
    fake::reset();
    dir_.reset(new QTemporaryDir);
    QVERIFY(dir_->isValid());
    Log::open(dir_->path(), QStringLiteral("0.2.0.7"));
    ::fake_set_registered(1);
    session_.reset(new WaSession);
    session_->setLocalFolder(QDir::toNativeSeparators(dir_->path()));
    session_->setAppVersion(QStringLiteral("0.2.0.7"));
    QVERIFY(session_->start());
}

void TestProfileView::cleanup()
{
    session_.reset();
    Log::flush();
}

void TestProfileView::push(const QJsonObject &event)
{
    QSignalSpy batch(session_->client(), SIGNAL(batchDone()));
    fake::push(event);
    QTRY_VERIFY(batch.count() >= 1);
}

void TestProfileView::setMe(const QString &name)
{
    QJsonObject m;
    m.insert(QStringLiteral("jid"), me());
    if (!name.isEmpty())
        m.insert(QStringLiteral("name"), name);
    QJsonObject e = testutil::event(QStringLiteral("me"));
    e.insert(QStringLiteral("me"), m);
    push(e);
}

QJsonObject TestProfileView::updateRequest(int i) const
{
    const QStringList calls = fake::calls("wa_update_profile");
    return i < calls.size() ? QJsonDocument::fromJson(calls.at(i).toUtf8()).object() : QJsonObject();
}

void TestProfileView::showsAccount()
{
    // Учётной записи ещё нет (me не приходило): спрашивается у ядра.
    QJsonObject stored;
    stored.insert(QStringLiteral("jid"), me());
    stored.insert(QStringLiteral("name"), QStringLiteral("Илья"));
    fake::answer("wa_get_me", QString(), stored);
    QScopedPointer<ProfileView> view(session_->createProfileView());
    QTRY_COMPARE(view->title(), QStringLiteral("Илья"));
    QCOMPARE(view->jid(), me());
    QCOMPARE(view->name(), QStringLiteral("Илья"));
    QCOMPARE(view->phone(), text::phone(me()));
    QCOMPARE(view->initials(), text::initials(QStringLiteral("Илья")));
    QVERIFY(!view->canSave());          // ничего не изменилось
    QVERIFY(!view->busy());
    QCOMPARE(view->busyText(), QString());
    QVERIFY(!view->hasPhoto());

    // Без имени - на фото номер.
    setMe(QString());
    QTRY_COMPARE(view->title(), text::phone(me()));
}

void TestProfileView::aboutAndPhotoFromCore()
{
    setMe(QStringLiteral("Илья"));
    QJsonObject card;
    card.insert(QStringLiteral("jid"), me());
    card.insert(QStringLiteral("status"), QStringLiteral("сохранённое"));
    fake::answer("wa_get_contact", me(), card);
    fake::answer("wa_profile_picture_ex", me() + QStringLiteral("\t3"), QByteArray("C:\\wa\\me_kept.jpg"));
    fake::answer("wa_profile_picture", me() + QStringLiteral("\t1"), QByteArray("C:\\wa\\me_full.jpg"));
    ::fake_hold("wa_profile_picture", 1);
    QScopedPointer<ProfileView> view(session_->createProfileView());
    // Без связи - сохранённое, и с WhatsApp не спрашивает.
    QTRY_COMPARE(view->about(), QStringLiteral("сохранённое"));
    QCOMPARE(view->aboutDate(), QString());
    QCOMPARE(view->aboutLeft(), QStringLiteral("осталось ") + QString::number(139 - 11));
    QTRY_COMPARE(view->photo(), QStringLiteral("C:\\wa\\me_kept.jpg"));
    QVERIFY(view->hasPhoto());
    ::fake_hold("wa_profile_picture", 0);
    QTRY_COMPARE(view->photo(), QStringLiteral("C:\\wa\\me_full.jpg"));
    QCOMPARE(fake::count("wa_get_about"), 0);

    // Связь появилась - свежие с датой.
    QJsonObject about;
    about.insert(QStringLiteral("about"), QStringLiteral("На работе"));
    about.insert(QStringLiteral("setAt"), double(testutil::localSecs(QDate(2026, 3, 12), 9, 30)));
    fake::answer("wa_get_about", me(), about);
    push(testutil::stateEvent(QStringLiteral("open"), 0, QString()));
    QTRY_COMPARE(view->about(), QStringLiteral("На работе"));
    QCOMPARE(view->aboutDate(), QStringLiteral("изменено 12 марта 2026"));
    QCOMPARE(fake::lastCall("wa_get_about"), me());
    QVERIFY(!view->canSave());
}

void TestProfileView::nothingChangesByItself()
{
    // Правило переноса: профиль меняется только по действию человека.
    setMe(QStringLiteral("Илья"));
    push(testutil::stateEvent(QStringLiteral("open"), 0, QString()));
    QScopedPointer<ProfileView> view(session_->createProfileView());
    QJsonObject e = testutil::event(QStringLiteral("avatar"));
    e.insert(QStringLiteral("jid"), me());
    push(e);
    setMe(QStringLiteral("Илья Высоцкий"));
    view->setName(QStringLiteral("Черновик"));     // набрали, но не сохранили
    QTest::qWait(200);
    QCOMPARE(fake::count("wa_update_profile"), 0);
    view->save();
    QTRY_COMPARE(fake::count("wa_update_profile"), 1);
}

void TestProfileView::savesOnlyWhatChanged()
{
    setMe(QStringLiteral("Илья"));
    QScopedPointer<ProfileView> view(session_->createProfileView());
    QTRY_COMPARE(view->name(), QStringLiteral("Илья"));

    // Только «сведения».
    view->setAbout(QStringLiteral("  Занят  "));
    QVERIFY(view->canSave());
    view->save();
    QTRY_COMPARE(fake::count("wa_update_profile"), 1);
    QCOMPARE(fake::lastCall("wa_update_profile"), QStringLiteral("{\"about\":\"Занят\"}"));
    QTRY_VERIFY(!view->busy());
    QVERIFY(!view->canSave());
    // Сохранённое сегодня - дата под полем.
    QCOMPARE(view->aboutDate(), QStringLiteral("изменено ") + text::longDate(QDate::currentDate()));

    // Только имя.
    view->setName(QStringLiteral("Илья В."));
    view->save();
    QTRY_COMPARE(fake::count("wa_update_profile"), 2);
    QCOMPARE(json::str(updateRequest(1), "name"), QStringLiteral("Илья В."));
    QVERIFY(!updateRequest(1).contains(QStringLiteral("about")));
    QTRY_COMPARE(view->title(), QStringLiteral("Илья В."));

    // И то и другое - двумя запросами; уже сохранённое не уходит снова.
    view->setName(QStringLiteral("Илья"));
    view->setAbout(QStringLiteral("Свободен"));
    view->save();
    QTRY_COMPARE(fake::count("wa_update_profile"), 4);
    QStringList kinds;
    for (int i = 2; i < 4; ++i)
        kinds << updateRequest(i).keys().join(QLatin1Char(','));
    kinds.sort();
    QCOMPARE(kinds, QStringList() << QStringLiteral("about") << QStringLiteral("name"));
    QTRY_VERIFY(!view->busy());
    view->save();
    QTest::qWait(50);
    QCOMPARE(fake::count("wa_update_profile"), 4);
}

void TestProfileView::limits()
{
    setMe(QStringLiteral("Илья"));
    QScopedPointer<ProfileView> view(session_->createProfileView());
    QTRY_COMPARE(view->name(), QStringLiteral("Илья"));
    // Пустое имя WhatsApp не берёт.
    view->setName(QStringLiteral("   "));
    QVERIFY(!view->canSave());
    view->save();
    QTest::qWait(50);
    QCOMPARE(fake::count("wa_update_profile"), 0);

    // Длиннее 25 и 139 - обрезается (поля страницы и так не дают больше).
    const QString longName = QString(30, QChar(0x0416));          // «Ж» × 30
    const QString longAbout = QString(150, QLatin1Char('a'));
    view->setName(longName);
    view->setAbout(longAbout);
    QCOMPARE(view->aboutLeft(), QStringLiteral("осталось 0"));
    view->save();
    QTRY_COMPARE(fake::count("wa_update_profile"), 2);
    QString name;
    QString about;
    for (int i = 0; i < 2; ++i) {
        const QJsonObject q = updateRequest(i);
        if (q.contains(QStringLiteral("name")))
            name = json::str(q, "name");
        else
            about = json::str(q, "about");
    }
    QCOMPARE(name, QString(int(ProfileView::kNameMax), QChar(0x0416)));
    QCOMPARE(about.size(), int(ProfileView::kAboutMax));
    view->setAbout(QStringLiteral("abc"));
    QCOMPARE(view->aboutLeft(), QStringLiteral("осталось 136"));
}

void TestProfileView::busyUntilAnswered()
{
    setMe(QStringLiteral("Илья"));
    QScopedPointer<ProfileView> view(session_->createProfileView());
    QTRY_COMPARE(view->name(), QStringLiteral("Илья"));
    ::fake_hold("wa_update_profile", 1);
    view->setName(QStringLiteral("Новое имя"));
    QSignalSpy busy(view.data(), SIGNAL(busyChanged()));
    view->save();
    QVERIFY(view->busy());
    QCOMPARE(view->busyText(), QStringLiteral("сохранение…"));
    QVERIFY(!view->canSave());      // второй раз не уйдёт, пока первое в пути
    view->save();
    QTRY_COMPARE(::fake_held_calls("wa_update_profile"), 1);
    QTest::qWait(50);
    QVERIFY(view->busy());
    ::fake_hold("wa_update_profile", 0);
    QTRY_VERIFY(!view->busy());
    QCOMPARE(fake::count("wa_update_profile"), 1);
    QVERIFY(busy.count() >= 2);
    QCOMPARE(view->busyText(), QString());
}

void TestProfileView::failureKeepsDraft()
{
    setMe(QStringLiteral("Илья"));
    QScopedPointer<ProfileView> view(session_->createProfileView());
    QTRY_COMPARE(view->name(), QStringLiteral("Илья"));
    QSignalSpy alert(view.data(), SIGNAL(alert(QString,QString)));
    fake::fail("wa_update_profile", QString(), QStringLiteral("not connected"));
    view->setName(QStringLiteral("Иван"));
    view->save();
    QTRY_COMPARE(alert.count(), 1);
    QCOMPARE(alert.at(0).at(0).toString(), QStringLiteral("Имя не сохранилось"));
    QCOMPARE(alert.at(0).at(1).toString(), QStringLiteral("Нет соединения с WhatsApp."));
    QCOMPARE(view->name(), QStringLiteral("Иван"));
    QCOMPARE(view->title(), QStringLiteral("Илья"));
    QVERIFY(view->canSave());       // можно снова

    fake::fail("wa_update_profile", QString(), QStringLiteral("bad request (400)"));
    view->setName(QStringLiteral("Илья"));
    view->setAbout(QStringLiteral("x"));
    view->save();
    QTRY_COMPARE(alert.count(), 2);
    QCOMPARE(alert.at(1).at(0).toString(), QStringLiteral("Сведения не сохранились"));
    QCOMPARE(alert.at(1).at(1).toString(), QStringLiteral("bad request (400)"));
    QCOMPARE(view->about(), QStringLiteral("x"));
}

void TestProfileView::untouchedFollowsFresh()
{
    setMe(QStringLiteral("Илья"));
    QScopedPointer<ProfileView> view(session_->createProfileView());
    QTRY_COMPARE(view->name(), QStringLiteral("Илья"));
    // Имя сменили на телефоне - нетронутое поле за ним.
    setMe(QStringLiteral("Илья В."));
    QTRY_COMPARE(view->name(), QStringLiteral("Илья В."));
    QCOMPARE(view->title(), QStringLiteral("Илья В."));
    // Тронутое - нет: черновик человека не затирается.
    view->setName(QStringLiteral("Мой черновик"));
    setMe(QStringLiteral("Илья Высоцкий"));
    QTRY_COMPARE(view->title(), QStringLiteral("Илья Высоцкий"));
    QCOMPARE(view->name(), QStringLiteral("Мой черновик"));

    // То же со «сведениями»: свежие пришли, пока человек набирал.
    QJsonObject about;
    about.insert(QStringLiteral("about"), QStringLiteral("С WhatsApp"));
    about.insert(QStringLiteral("setAt"), 1700000000.0);
    fake::answer("wa_get_about", me(), about);
    ::fake_hold("wa_get_about", 1);
    push(testutil::stateEvent(QStringLiteral("open"), 0, QString()));
    QTRY_COMPARE(::fake_held_calls("wa_get_about"), 1);
    view->setAbout(QStringLiteral("набираю"));
    ::fake_hold("wa_get_about", 0);
    QTRY_VERIFY(!view->aboutDate().isEmpty());
    QCOMPARE(view->about(), QStringLiteral("набираю"));
}

void TestProfileView::changePhoto()
{
    setMe(QStringLiteral("Илья"));
    fake::answer("wa_profile_picture", me() + QStringLiteral("\t1"), QByteArray("C:\\wa\\me_full.jpg"));
    QScopedPointer<ProfileView> view(session_->createProfileView());
    QTRY_COMPARE(view->photo(), QStringLiteral("C:\\wa\\me_full.jpg"));
    const int asked = fake::calls("wa_profile_picture").filter(me() + QStringLiteral("\t1")).size();

    // Копия выбранного в папке исходящих (её сделала страница).
    const QString copy = QDir::toNativeSeparators(dir_->path() + QStringLiteral("/0123456789ab.jpg"));
    {
        QFile f(copy);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("\xFF\xD8\xFF");
    }
    QSignalSpy forgotten(session_->avatars(), SIGNAL(forgotten(QString)));
    ::fake_hold("wa_update_profile", 1);
    view->setPhoto(copy);
    QVERIFY(view->busy());
    QCOMPARE(view->busyText(), QStringLiteral("фото загружается…"));
    QTRY_COMPARE(::fake_held_calls("wa_update_profile"), 1);
    QCOMPARE(json::str(fake::lastRequest("wa_update_profile"), "photo"), copy);
    QVERIFY(QFile::exists(copy));       // ядро читает файл внутри вызова
    ::fake_hold("wa_update_profile", 0);
    QTRY_VERIFY(!view->busy());
    QVERIFY(!QFile::exists(copy));      // после ответа копия не нужна
    // Фото перечитано, прежняя картинка - из кэша загрузчика.
    QTRY_VERIFY(fake::calls("wa_profile_picture").filter(me() + QStringLiteral("\t1")).size() > asked);
    QVERIFY(forgotten.count() >= 1);
    QCOMPARE(forgotten.at(0).at(0).toString(), QStringLiteral("C:\\wa\\me_full.jpg"));
    QTRY_COMPARE(view->photo(), QStringLiteral("C:\\wa\\me_full.jpg"));

    // Событие avatar своего jid (сменили на телефоне) - тоже перечитать.
    const int before = fake::calls("wa_profile_picture").filter(me() + QStringLiteral("\t1")).size();
    QJsonObject e = testutil::event(QStringLiteral("avatar"));
    e.insert(QStringLiteral("jid"), me());
    push(e);
    QTRY_VERIFY(fake::calls("wa_profile_picture").filter(me() + QStringLiteral("\t1")).size() > before);
    // Чужое - нет.
    const int after = fake::calls("wa_profile_picture").filter(me() + QStringLiteral("\t1")).size();
    e.insert(QStringLiteral("jid"), QStringLiteral("79005550001@s.whatsapp.net"));
    push(e);
    QTest::qWait(100);
    QCOMPARE(fake::calls("wa_profile_picture").filter(me() + QStringLiteral("\t1")).size(), after);

    // Неудача - сообщение, копия всё равно удалена.
    QSignalSpy alert(view.data(), SIGNAL(alert(QString,QString)));
    {
        QFile f(copy);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("x");
    }
    fake::fail("wa_update_profile", QString(), QStringLiteral("not connected"));
    view->setPhoto(copy);
    QTRY_COMPARE(alert.count(), 1);
    QCOMPARE(alert.at(0).at(0).toString(), QStringLiteral("Фото не сменилось"));
    QVERIFY(!QFile::exists(copy));
}

void TestProfileView::removePhoto()
{
    setMe(QStringLiteral("Илья"));
    fake::answer("wa_profile_picture", me() + QStringLiteral("\t1"), QByteArray("C:\\wa\\me_full.jpg"));
    QScopedPointer<ProfileView> view(session_->createProfileView());
    QTRY_VERIFY(view->hasPhoto());
    fake::answer("wa_profile_picture", me() + QStringLiteral("\t1"), QByteArray(""));
    view->removePhoto();
    QVERIFY(view->busy());
    QCOMPARE(view->busyText(), QStringLiteral("фото удаляется…"));
    QTRY_VERIFY(!view->hasPhoto());
    QCOMPARE(fake::lastCall("wa_update_profile"), QStringLiteral("{\"removePhoto\":true}"));
    QTRY_VERIFY(!view->busy());
    // Событие avatar после удаления: фото нет - буквы.
    QJsonObject e = testutil::event(QStringLiteral("avatar"));
    e.insert(QStringLiteral("jid"), me());
    push(e);
    QTest::qWait(100);
    QVERIFY(!view->hasPhoto());
}

void TestProfileView::photoOutlivesPage()
{
    // Страница ушла, пока фото выгружалось: копия всё равно удаляется, а
    // неудача - диалогом приложения (WaSession::failed).
    setMe(QStringLiteral("Илья"));
    const QString copy = QDir::toNativeSeparators(dir_->path() + QStringLiteral("/ba9876543210.jpg"));
    {
        QFile f(copy);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("x");
    }
    QSignalSpy failed(session_.data(), SIGNAL(failed(QString,QString)));
    fake::fail("wa_update_profile", QString(), QStringLiteral("not connected"));
    ::fake_hold("wa_update_profile", 1);
    {
        QScopedPointer<ProfileView> view(session_->createProfileView());
        view->setPhoto(copy);
        QTRY_COMPARE(::fake_held_calls("wa_update_profile"), 1);
    }
    ::fake_hold("wa_update_profile", 0);
    QTRY_VERIFY(!QFile::exists(copy));
    QTRY_COMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("Фото не сменилось"));
    QCOMPARE(failed.at(0).at(1).toString(), QStringLiteral("Нет соединения с WhatsApp."));
}

// ===================================================== ревью ui2

void TestProfileView::untouchedNotSent()
{
    // Имя с пробелами по краям и «сведения» длиннее 139 (125 букв, десять
    // смайлов и перевод строки - так их задали на телефоне): открыли -
    // «сохранить» выключено; правка одного поля уходит одна, другое - как
    // было, не обрезанное.
    const QString name = QStringLiteral(" Илья ");
    QString about = QString(125, QLatin1Char('a'));
    for (int i = 0; i < 10; ++i)
        about += smile();
    about += QLatin1Char('\n');
    QCOMPARE(about.size(), 146);
    setMe(name);
    QJsonObject card;
    card.insert(QStringLiteral("jid"), me());
    card.insert(QStringLiteral("status"), about);
    fake::answer("wa_get_contact", me(), card);
    QScopedPointer<ProfileView> view(session_->createProfileView());
    QTRY_COMPARE(view->about(), about);
    QCOMPARE(view->name(), name);
    QVERIFY(!view->canSave());
    view->save();
    QTest::qWait(50);
    QCOMPARE(fake::count("wa_update_profile"), 0);

    // Только «сведения»: имя не уходит.
    view->setAbout(QStringLiteral("Свободен"));
    QVERIFY(view->canSave());
    view->save();
    QTRY_COMPARE(fake::count("wa_update_profile"), 1);
    QCOMPARE(updateRequest(0).keys(), QStringList() << QStringLiteral("about"));
    QCOMPARE(json::str(updateRequest(0), "about"), QStringLiteral("Свободен"));
    QTRY_VERIFY(!view->busy());
    QCOMPARE(view->name(), name);
    QVERIFY(!view->canSave());

    // Имя на телефоне сменили на длинное (22 буквы и два смайла - 26
    // единиц): нетронутое поле за ним, и «сохранить» от этого не включается.
    QString longName = QString(22, QChar(0x0416));
    longName += smile();
    longName += smile();
    setMe(longName);
    QTRY_COMPARE(view->name(), longName);
    QVERIFY(!view->canSave());
    // Только «сведения» - имя не уходит и не режется.
    view->setAbout(QStringLiteral("Занят"));
    view->save();
    QTRY_COMPARE(fake::count("wa_update_profile"), 2);
    QCOMPARE(updateRequest(1).keys(), QStringList() << QStringLiteral("about"));
    QTRY_VERIFY(!view->busy());
    QCOMPARE(view->name(), longName);
    // Пробел, добавленный к тому же значению, - не изменение.
    view->setAbout(QStringLiteral("Занят "));
    QVERIFY(!view->canSave());
}

void TestProfileView::cutAtCharacterBoundary()
{
    // Тронутое поле длиннее предела режется - но не посреди смайла: половина
    // суррогатной пары ушла бы в WhatsApp знаком «?».
    setMe(QStringLiteral("Илья"));
    QScopedPointer<ProfileView> view(session_->createProfileView());
    QTRY_COMPARE(view->name(), QStringLiteral("Илья"));
    view->setName(QString(24, QLatin1Char('a')) + smile());       // 26 единиц
    QString about = QString(138, QLatin1Char('b'));
    about += smile();                                              // 140
    view->setAbout(about);
    view->save();
    QTRY_COMPARE(fake::count("wa_update_profile"), 2);
    QString sentName;
    QString sentAbout;
    for (int i = 0; i < 2; ++i) {
        const QJsonObject q = updateRequest(i);
        if (q.contains(QStringLiteral("name")))
            sentName = json::str(q, "name");
        else
            sentAbout = json::str(q, "about");
    }
    QCOMPARE(sentName, QString(24, QLatin1Char('a')));
    QCOMPARE(sentAbout, QString(138, QLatin1Char('b')));
    // Смайл, который помещается целиком, остаётся.
    QTRY_VERIFY(!view->busy());
    view->setName(QString(23, QLatin1Char('c')) + smile());       // ровно 25
    view->save();
    QTRY_COMPARE(fake::count("wa_update_profile"), 3);
    QCOMPARE(json::str(updateRequest(2), "name"), QString(23, QLatin1Char('c')) + smile());
}

void TestProfileView::photoGoneDropsCache()
{
    // Фото убрали на телефоне: показано сохранённое, свежий ответ «нет» (ядро
    // стёрло файл) - буквы, и картинка - прочь из кэша загрузчика.
    setMe(QStringLiteral("Илья"));
    fake::answer("wa_profile_picture_ex", me() + QStringLiteral("\t3"), QByteArray("C:\\wa\\me_full.jpg"));
    fake::answer("wa_profile_picture", me() + QStringLiteral("\t1"), QByteArray(""));
    ::fake_hold("wa_profile_picture", 1);
    QScopedPointer<ProfileView> view(session_->createProfileView());
    QTRY_COMPARE(view->photo(), QStringLiteral("C:\\wa\\me_full.jpg"));
    QSignalSpy forgotten(session_->avatars(), SIGNAL(forgotten(QString)));
    ::fake_hold("wa_profile_picture", 0);
    QTRY_VERIFY(!view->hasPhoto());
    QCOMPARE(forgotten.count(), 1);
    QCOMPARE(forgotten.at(0).at(0).toString(), QStringLiteral("C:\\wa\\me_full.jpg"));
}

void TestProfileView::photoChangedWhileAway()
{
    // Профиль открыли и закрыли, фото сменили на телефоне (ядро стёрло файлы
    // и прислало avatar, страницы нет): прежняя картинка выброшена из кэша
    // загрузчика - новая ляжет в тот же файл, и следующее открытие покажет её.
    setMe(QStringLiteral("Илья"));
    fake::answer("wa_profile_picture", me() + QStringLiteral("\t1"), QByteArray("C:\\wa\\me_full.jpg"));
    {
        QScopedPointer<ProfileView> view(session_->createProfileView());
        QTRY_COMPARE(view->photo(), QStringLiteral("C:\\wa\\me_full.jpg"));
    }
    QSignalSpy forgotten(session_->avatars(), SIGNAL(forgotten(QString)));
    QJsonObject e = testutil::event(QStringLiteral("avatar"));
    e.insert(QStringLiteral("jid"), me());
    push(e);
    QCOMPARE(forgotten.count(), 1);
    QCOMPARE(forgotten.at(0).at(0).toString(), QStringLiteral("C:\\wa\\me_full.jpg"));
}

QTEST_GUILESS_MAIN(TestProfileView)
#include "tst_profileview.moc"
