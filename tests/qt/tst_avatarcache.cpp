// client/avatarcache: кто и когда спрашивает у ядра аватарки (Ui/Avatars.cs).
//
// Не больше двух запросов разом (семафор Avatars в C#: иначе список из сотни
// чатов открыл бы сотню соединений), последним пришёл - первым ушёл (при
// прокрутке первыми идут строки, видные сейчас), неудача не навсегда
// (retryFailed при открытии соединения), смена аватарки - forget(): сначала
// forgotten(path) для кэша картинок, потом changed(jid).
//
// Ревью ui2: большая картинка (сведения, свой профиль), показанная из файла
// ядра (showFull), при смене аватарки тоже выбрасывается из кэша картинок -
// и когда маленькой здесь нет (свой jid); файл, переписанный с прошлого
// показа (перекачан через сутки, события avatar нет), - при следующем показе.

#include <QtTest/QtTest>

#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>

#include "avatarcache.h"
#include "support/fake.h"
#include "wa/coreapi.h"
#include "wa/waclient.h"

using namespace wa;

class TestAvatarCache : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();
    void twoAtATimeNewestFirst();
    void knownPath();
    void failedIsRetried();
    void forgetKnown();
    void forgetWhileFetching();
    void fullForgottenWithAvatar();
    void fullRewrittenBetweenShows();

private:
    QTemporaryDir dir_;
    WaClient *client_;
    AvatarCache *cache_;
};

namespace {

QString jid(char c)
{
    return QStringLiteral("7900000000%1@s.whatsapp.net").arg(QLatin1Char(c));
}

QStringList requested()
{
    QStringList out;
    const QStringList calls = fake::calls("wa_profile_picture");
    for (int i = 0; i < calls.size(); ++i)
        out.append(calls.at(i).section(QLatin1Char('\t'), 0, 0));
    return out;
}

} // namespace

void TestAvatarCache::initTestCase()
{
    QVERIFY(dir_.isValid());
    QString error;
    QVERIFY2(loadCore(&error), qPrintable(error));
}

void TestAvatarCache::init()
{
    fake::reset();
    client_ = new WaClient;
    QVERIFY(client_->start(dir_.path(), QByteArray("{}")));
    cache_ = new AvatarCache(client_);
}

void TestAvatarCache::cleanup()
{
    ::fake_hold("wa_profile_picture", 0);
    delete cache_;
    delete client_;
}

void TestAvatarCache::twoAtATimeNewestFirst()
{
    ::fake_hold("wa_profile_picture", 1);
    const char names[] = { 'a', 'b', 'c', 'd', 'e' };
    for (int i = 0; i < 5; ++i)
        QCOMPARE(cache_->path(jid(names[i])), QString());   // пока неизвестно
    QCOMPARE(cache_->path(jid('a')), QString());            // второй раз - не новый запрос
    QTRY_COMPARE(::fake_held_calls("wa_profile_picture"), 2);
    QTest::qWait(100);
    QCOMPARE(fake::count("wa_profile_picture"), 2);         // не больше двух разом
    QStringList first = requested();
    first.sort();
    QCOMPARE(first, QStringList() << jid('d') << jid('e'));   // последние - первыми
    ::fake_hold("wa_profile_picture", 0);
    QTRY_COMPARE(fake::count("wa_profile_picture"), 5);
    const QStringList all = requested();
    QCOMPARE(QStringList(all.mid(2)), QStringList() << jid('c') << jid('b') << jid('a'));
    QCOMPARE(fake::lastCall("wa_profile_picture").section(QLatin1Char('\t'), 1), QStringLiteral("0"));   // не полная
}

void TestAvatarCache::knownPath()
{
    fake::answer("wa_profile_picture", jid('a'), QByteArray("C:\\data\\wa\\avatars\\a.jpg"));
    QSignalSpy changed(cache_, SIGNAL(changed(QString)));
    QCOMPARE(cache_->path(jid('a')), QString());
    QTRY_COMPARE(changed.count(), 1);
    QCOMPARE(changed.at(0).at(0).toString(), jid('a'));
    QCOMPARE(cache_->path(jid('a')), QStringLiteral("C:\\data\\wa\\avatars\\a.jpg"));
    QCOMPARE(fake::count("wa_profile_picture"), 1);           // известное больше не спрашивается
}

void TestAvatarCache::failedIsRetried()
{
    // Пустой ответ («нет или скрыта») и ошибка - силуэт, без changed.
    fake::fail("wa_profile_picture", jid('b'), QStringLiteral("not connected"));
    QSignalSpy changed(cache_, SIGNAL(changed(QString)));
    cache_->path(jid('a'));
    cache_->path(jid('b'));
    QTRY_COMPARE(fake::count("wa_profile_picture"), 2);
    QTest::qWait(100);
    QCOMPARE(changed.count(), 0);
    cache_->path(jid('a'));
    QTest::qWait(50);
    QCOMPARE(fake::count("wa_profile_picture"), 2);           // до повтора - не спрашивать

    // Соединение открылось: неудавшиеся - заново.
    fake::answer("wa_profile_picture", jid('b'), QByteArray("C:\\b.jpg"));
    cache_->retryFailed();
    QCOMPARE(changed.count(), 2);                              // строки перечитают роль
    QCOMPARE(cache_->path(jid('b')), QString());
    QTRY_COMPARE(cache_->path(jid('b')), QStringLiteral("C:\\b.jpg"));
}

void TestAvatarCache::forgetKnown()
{
    fake::answer("wa_profile_picture", jid('a'), QByteArray("C:\\a.jpg"));
    cache_->path(jid('a'));
    QTRY_COMPARE(cache_->path(jid('a')), QStringLiteral("C:\\a.jpg"));
    QSignalSpy forgotten(cache_, SIGNAL(forgotten(QString)));
    QSignalSpy changed(cache_, SIGNAL(changed(QString)));
    connect(cache_, &AvatarCache::forgotten, this, [&changed](const QString &) {
        QCOMPARE(changed.count(), 0);                          // сначала кэш картинок
    });
    cache_->forget(jid('a'));
    QCOMPARE(forgotten.count(), 1);
    QCOMPARE(forgotten.at(0).at(0).toString(), QStringLiteral("C:\\a.jpg"));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(cache_->path(jid('a')), QString());               // спросится снова
    QTRY_COMPARE(fake::count("wa_profile_picture"), 2);
    QTRY_COMPARE(changed.count(), 2);                          // и путь снова известен
    cache_->forget(jid('z'));                                  // неизвестный - ничего
    QCOMPARE(changed.count(), 2);
    QCOMPARE(forgotten.count(), 1);
}

void TestAvatarCache::forgetWhileFetching()
{
    ::fake_hold("wa_profile_picture", 1);
    QSignalSpy changed(cache_, SIGNAL(changed(QString)));
    cache_->path(jid('a'));
    QTRY_COMPARE(::fake_held_calls("wa_profile_picture"), 1);
    cache_->forget(jid('a'));                                  // и так спросится заново
    QCOMPARE(changed.count(), 0);
    ::fake_hold("wa_profile_picture", 0);
    QTRY_COMPARE(::fake_held_calls("wa_profile_picture"), 0);
}

void TestAvatarCache::fullForgottenWithAvatar()
{
    // Профиль открыли и закрыли, фото сменили на телефоне: ядро стёрло файлы
    // и прислало avatar. Новая ляжет в тот же файл - старая большая не должна
    // вернуться из кэша картинок при следующем открытии.
    QSignalSpy forgotten(cache_, SIGNAL(forgotten(QString)));
    QVERIFY(!cache_->showFull(jid('m'), QStringLiteral("C:\\wa\\m_full.jpg")));
    QCOMPARE(forgotten.count(), 0);
    cache_->forget(jid('m'));                                  // маленькой здесь нет
    QCOMPARE(forgotten.count(), 1);
    QCOMPARE(forgotten.at(0).at(0).toString(), QStringLiteral("C:\\wa\\m_full.jpg"));
    cache_->forget(jid('m'));                                  // уже выброшена
    QCOMPARE(forgotten.count(), 1);

    // Маленькая известна - обе.
    fake::answer("wa_profile_picture", jid('a'), QByteArray("C:\\a.jpg"));
    cache_->path(jid('a'));
    QTRY_COMPARE(cache_->path(jid('a')), QStringLiteral("C:\\a.jpg"));
    cache_->showFull(jid('a'), QStringLiteral("C:\\a_full.jpg"));
    cache_->forget(jid('a'));
    QCOMPARE(forgotten.count(), 3);
    QStringList paths;
    paths << forgotten.at(1).at(0).toString() << forgotten.at(2).at(0).toString();
    paths.sort();
    QCOMPARE(paths, QStringList() << QStringLiteral("C:\\a.jpg") << QStringLiteral("C:\\a_full.jpg"));

    // Большой больше нет (убрана, скрыта) - только она.
    cache_->showFull(jid('b'), QStringLiteral("C:\\b_full.jpg"));
    cache_->forgetFull(jid('b'));
    QCOMPARE(forgotten.count(), 4);
    QCOMPARE(forgotten.at(3).at(0).toString(), QStringLiteral("C:\\b_full.jpg"));
    cache_->forgetFull(jid('b'));
    QCOMPARE(forgotten.count(), 4);
}

void TestAvatarCache::fullRewrittenBetweenShows()
{
    // Ядро перекачало большую в тот же файл, а страница тем временем
    // закрывалась: при следующем показе прежняя картинка - прочь из кэша, и
    // путь надо поставить заново (true). Не переписан - ничего.
    QTemporaryDir files;
    QVERIFY(files.isValid());
    const QString path = files.path() + QStringLiteral("/x_full.jpg");
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("old");
    }
    QSignalSpy forgotten(cache_, SIGNAL(forgotten(QString)));
    QVERIFY(!cache_->showFull(jid('x'), path));
    QVERIFY(!cache_->showFull(jid('x'), path));
    QCOMPARE(forgotten.count(), 0);
    QTest::qWait(50);
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("fresh picture");
    }
    QVERIFY(cache_->showFull(jid('x'), path));
    QCOMPARE(forgotten.count(), 1);
    QCOMPARE(forgotten.at(0).at(0).toString(), path);
    QVERIFY(!cache_->showFull(jid('x'), path));                // уже новая
    QCOMPARE(forgotten.count(), 1);
}

QTEST_GUILESS_MAIN(TestAvatarCache)
#include "tst_avatarcache.moc"
