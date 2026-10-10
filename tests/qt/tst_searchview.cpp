// Поиск по сообщениям (client/searchview; перенос SearchPage и SearchModel
// Sup) против поддельного ядра:
//   * спрашивается через паузу после последней буквы (Sup: 300 мс), один
//     раз на серию; ответ на устаревший запрос не показывается;
//   * пустая строка - найденного нет сразу, видны недавние поиски;
//   * строки: чат, время, текст одной строкой («Вы: …», в группе «Имя: …»),
//     ключ «чат\nid»;
//   * следующая страница - старше последней найденной, вставками меньше 24;
//   * запоминается отправленное (Enter) и то, по чему открыли найденное;
//     «очистить» - недавних нет;
//   * тексты пустого экрана - дословно.

#include <QtTest/QtTest>

#include <QtCore/QDir>
#include <QtCore/QTemporaryDir>

#include "json/jsonread.h"
#include "log/log.h"
#include "searchview.h"
#include "session.h"
#include "support/fake.h"
#include "support/listmirror.h"
#include "support/testutil.h"
#include "text/formats.h"
#include "text/markup.h"
#include "wa/coreapi.h"
#include "wa/waclient.h"

using namespace wa;

namespace {

const qint64 kBase = 1741777500;

QJsonObject hit(const QString &chat, const QString &id, qint64 ts, const QString &text)
{
    QJsonObject h;
    h.insert(QStringLiteral("chat"), chat);
    h.insert(QStringLiteral("title"), QStringLiteral("Анна"));
    h.insert(QStringLiteral("id"), id);
    h.insert(QStringLiteral("ts"), double(ts));
    h.insert(QStringLiteral("kind"), QStringLiteral("text"));
    h.insert(QStringLiteral("text"), text);
    h.insert(QStringLiteral("sender"), chat);
    return h;
}

QJsonArray hits(int from, int n)
{
    QJsonArray a;
    for (int i = from + n - 1; i >= from; --i)
        a.append(hit(QStringLiteral("79001234567@s.whatsapp.net"), QStringLiteral("H%1").arg(i, 3, 10, QLatin1Char('0')),
                     kBase + i, QStringLiteral("привет %1").arg(i)));
    return a;
}

QString queryRule(const QString &q)
{
    return fake::key("query", q);
}

} // namespace

class TestSearchView : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void debounceAsksOnce();
    void staleReplyDropped();
    void emptyQueryClears();
    void rowTexts();
    void pagesOlder();
    void historyRememberedAndCleared();
    void emptyTexts();
    void initialQuery();

private:
    SearchView *create(const QString &query = QString());

    QScopedPointer<QTemporaryDir> dir_;
    QScopedPointer<WaSession> session_;
    QScopedPointer<SearchView> view_;
};

void TestSearchView::initTestCase()
{
    qRegisterMetaType<QVector<int> >("QVector<int>");
    QString error;
    QVERIFY2(loadCore(&error), qPrintable(error));
}

void TestSearchView::init()
{
    fake::reset();
    dir_.reset(new QTemporaryDir);
    QVERIFY(dir_->isValid());
    Log::open(dir_->path(), QStringLiteral("0.2.0.7"));
    Log::setDetailed(true);
    ::fake_set_registered(1);
    session_.reset(new WaSession);
    session_->setLocalFolder(QDir::toNativeSeparators(dir_->path()));
    session_->setAppVersion(QStringLiteral("0.2.0.7"));
    QVERIFY(session_->start());
}

void TestSearchView::cleanup()
{
    view_.reset();
    session_.reset();
    Log::flush();
}

SearchView *TestSearchView::create(const QString &query)
{
    view_.reset(session_->createSearchView(query));
    return view_.data();
}

void TestSearchView::debounceAsksOnce()
{
    SearchView *v = create();
    v->setDebounce(80);
    fake::answer("wa_search_messages", queryRule(QStringLiteral("при")), hits(1, 3));
    v->setQuery(QStringLiteral("п"));
    QVERIFY(v->busy());                         // кольцо - сразу, запрос - после паузы
    v->setQuery(QStringLiteral("пр"));
    v->setQuery(QStringLiteral("при "));        // пробелы по краям не ищутся
    QCOMPARE(fake::count("wa_search_messages"), 0);
    QTRY_VERIFY(!v->busy());
    QCOMPARE(fake::count("wa_search_messages"), 1);
    const QJsonObject q = fake::lastRequest("wa_search_messages");
    QCOMPARE(json::str(q, "query"), QStringLiteral("при"));
    QCOMPARE(json::str(q, "chat"), QString());      // во всех чатах
    QCOMPARE(int(json::num(q, "beforeTs")), 0);
    QCOMPARE(int(json::num(q, "limit")), int(SearchView::kPage));
    QCOMPARE(v->results()->count(), 3);
    QCOMPARE(v->query(), QStringLiteral("при "));   // как введено - каретка на месте
    // То же самое ещё раз - не спрашивается.
    v->setQuery(QStringLiteral("при"));
    QVERIFY(!v->busy());
    QTest::qWait(150);
    QCOMPARE(fake::count("wa_search_messages"), 1);
}

void TestSearchView::staleReplyDropped()
{
    // Ответ на «ан» пришёл после того, как набрали «анна»: не показывать.
    SearchView *v = create();
    v->setDebounce(0);
    fake::answer("wa_search_messages", queryRule(QStringLiteral("ан")), hits(1, 5));
    fake::answer("wa_search_messages", queryRule(QStringLiteral("анна")), hits(100, 2));
    ::fake_hold("wa_search_messages", 1);
    v->setQuery(QStringLiteral("ан"));
    QTRY_COMPARE(::fake_held_calls("wa_search_messages"), 1);
    v->setQuery(QStringLiteral("анна"));
    QTest::qWait(30);
    ::fake_hold("wa_search_messages", 0);
    QTRY_VERIFY(!v->busy());
    QCOMPARE(fake::count("wa_search_messages"), 2);
    QCOMPARE(v->results()->count(), 2);
    QCOMPARE(v->results()->at(0).id, QStringLiteral("H101"));
    QTest::qWait(50);
    QCOMPARE(v->results()->count(), 2);
}

void TestSearchView::emptyQueryClears()
{
    SearchView *v = create();
    v->setDebounce(0);
    fake::answer("wa_search_messages", QString(), hits(1, 3));
    v->setQuery(QStringLiteral("привет"));
    QTRY_COMPARE(v->results()->count(), 3);
    QVERIFY(v->resultsShown());
    // Стёрли, пока следующий запрос ждал паузы: найденного нет сразу, и
    // запрос не уходит.
    v->setDebounce(200);
    v->setQuery(QStringLiteral("привет!"));
    v->setQuery(QString());
    QCOMPARE(v->results()->count(), 0);
    QVERIFY(!v->busy());
    QVERIFY(!v->resultsShown());
    QTest::qWait(300);
    QCOMPARE(fake::count("wa_search_messages"), 1);
}

void TestSearchView::rowTexts()
{
    const QString anna = QStringLiteral("79001234567@s.whatsapp.net");
    const QString group = QStringLiteral("120363000000000001@g.us");
    QJsonObject mine = hit(anna, QStringLiteral("A1"), kBase + 3, QStringLiteral("ну *привет*\nкак ты"));
    mine.insert(QStringLiteral("fromMe"), true);
    QJsonObject inGroup = hit(group, QStringLiteral("G1"), kBase + 2, QStringLiteral("привет всем"));
    inGroup.insert(QStringLiteral("group"), true);
    inGroup.insert(QStringLiteral("title"), QStringLiteral("Дача"));
    inGroup.insert(QStringLiteral("sender"), QStringLiteral("79005550000@s.whatsapp.net"));
    inGroup.insert(QStringLiteral("senderName"), QStringLiteral("Иван"));
    QJsonObject photo = hit(anna, QStringLiteral("A0"), kBase + 1, QStringLiteral("привет с моря"));
    photo.insert(QStringLiteral("kind"), QStringLiteral("image"));
    SearchView *v = create();
    v->setDebounce(0);
    fake::answer("wa_search_messages", QString(), QJsonArray() << mine << inGroup << photo);
    v->setQuery(QStringLiteral("привет"));
    QTRY_COMPARE(v->results()->count(), 3);
    SearchModel *m = v->results();
    QCOMPARE(m->data(m->index(0), SearchModel::KeyRole).toString(), anna + QStringLiteral("\nA1"));
    QCOMPARE(m->data(m->index(0), SearchModel::TitleRole).toString(), QStringLiteral("Анна"));
    QCOMPARE(m->data(m->index(0), SearchModel::TimeRole).toString(), text::chatTime(kBase + 3));
    QCOMPARE(m->data(m->index(0), SearchModel::TextRole).toString(),
             QStringLiteral("Вы: ") + text::oneLine(text::quotePreview(QStringLiteral("text"), QStringLiteral("ну *привет*\nкак ты"))));
    QVERIFY(!m->data(m->index(0), SearchModel::TextRole).toString().contains(QLatin1Char('\n')));
    QCOMPARE(m->data(m->index(0), SearchModel::PlaceholderRole).toString(), QString(QChar(0xE13D)));
    QCOMPARE(m->data(m->index(1), SearchModel::TextRole).toString(), QStringLiteral("Иван: привет всем"));
    QCOMPARE(m->data(m->index(1), SearchModel::PlaceholderRole).toString(), QString(QChar(0xE125)));
    QCOMPARE(m->data(m->index(2), SearchModel::TextRole).toString(),
             text::oneLine(text::quotePreview(QStringLiteral("image"), QStringLiteral("привет с моря"))));
    QCOMPARE(m->roleNames().size(), 6);
}

void TestSearchView::pagesOlder()
{
    SearchView *v = create();
    v->setDebounce(0);
    fake::answer("wa_search_messages", QStringLiteral("\"beforeTs\":0,"), hits(51, 50));
    v->setQuery(QStringLiteral("привет"));
    QTRY_COMPARE(v->results()->count(), 50);
    ListMirror mirror(v->results(), SearchModel::KeyRole);
    fake::answer("wa_search_messages", fake::key("beforeId", QStringLiteral("H051")), hits(21, 30));
    v->loadMore();
    QTRY_COMPARE(v->results()->count(), 80);
    QJsonObject q = fake::lastRequest("wa_search_messages");
    QCOMPARE(json::str(q, "query"), QStringLiteral("привет"));
    QCOMPARE(json::num(q, "beforeTs"), kBase + 51);
    QVERIFY(mirror.stats().maxBlock < 24);
    QCOMPARE(mirror.stats().bridgeResets(), 0);
    QCOMPARE(mirror.verify(), QString());
    // Короткая страница - больше нет.
    v->loadMore();
    QTest::qWait(50);
    QCOMPARE(fake::count("wa_search_messages"), 2);
}

void TestSearchView::historyRememberedAndCleared()
{
    SearchView *v = create();
    v->setDebounce(0);
    QSignalSpy changed(v, SIGNAL(historyChanged()));
    QVERIFY(!v->historyShown());
    // Отправили (Enter) - запомнили; сжатым, без повторов, новые первыми.
    v->setQuery(QStringLiteral("  мама   папа "));
    v->submit();
    QCOMPARE(v->history(), QStringList() << QStringLiteral("мама папа"));
    QVERIFY(changed.count() >= 1);
    QVERIFY(!v->historyShown());                     // строка не пуста
    fake::answer("wa_search_messages", QString(), hits(1, 2));
    v->setQuery(QStringLiteral("дача"));
    QTRY_COMPARE(v->results()->count(), 2);
    // Открыли найденное - запрос в недавние, ответ - ключ строки.
    QCOMPARE(v->open(0), QStringLiteral("79001234567@s.whatsapp.net\nH002"));
    QCOMPARE(v->history(), QStringList() << QStringLiteral("дача") << QStringLiteral("мама папа"));
    QCOMPARE(v->open(7), QString());
    v->setQuery(QString());
    QVERIFY(v->historyShown());
    // Десять последних.
    for (int i = 0; i < 12; ++i)
        session_->rememberSearch(QStringLiteral("слово %1").arg(i));
    QCOMPARE(v->history().size(), 10);
    QCOMPARE(v->history().first(), QStringLiteral("слово 11"));
    // Видна ли она другой странице поиска - из настроек.
    QScopedPointer<SearchView> other(session_->createSearchView(QString()));
    QCOMPARE(other->history(), v->history());
    v->clearHistory();
    QVERIFY(v->history().isEmpty());
    QVERIFY(!v->historyShown());
    QVERIFY(other->history().isEmpty());
}

void TestSearchView::emptyTexts()
{
    SearchView *v = create();
    v->setDebounce(0);
    QCOMPARE(v->emptyText(), QStringLiteral("Найдётся слово или начало слова в любом чате."));
    session_->rememberSearch(QStringLiteral("дача"));
    QCOMPARE(v->emptyText(), QString());             // есть недавние - их и видно
    v->setQuery(QStringLiteral("ёжик"));
    QCOMPARE(v->emptyText(), QString());             // пока ищется - ничего
    QTRY_VERIFY(!v->busy());
    QCOMPARE(v->emptyText(), QStringLiteral("Ничего не найдено по «ёжик»."));
}

void TestSearchView::initialQuery()
{
    // Из списка чатов: «найти «q» в сообщениях» - страница с этим запросом.
    fake::answer("wa_search_messages", QString(), hits(1, 1));
    SearchView *v = create(QStringLiteral("мама"));
    QCOMPARE(v->query(), QStringLiteral("мама"));
    QVERIFY(v->busy());
    QTRY_COMPARE(v->results()->count(), 1);
    QCOMPARE(json::str(fake::lastRequest("wa_search_messages"), "query"), QStringLiteral("мама"));
}

QTEST_GUILESS_MAIN(TestSearchView)
#include "tst_searchview.moc"
