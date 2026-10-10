// Медиа чата (перенос из Sup: ChatMediaModel, ChatInfoPage «медиа»,
// MediaPage.qml) против поддельного ядра:
//   * client/chatmediamodel - вид как WHERE ядра, страницы по 60 вставками
//     меньше 24 строк, роли строк галереи, события без перечитывания,
//     loadUntil / loadAll;
//   * client/chatmediaview - вкладка читается, когда её показали; нажатие:
//     фото и видео - просмотр, ссылка - браузер, документ - скачать (кольцо,
//     «не скачалось») и открыть, голосовое Opus - WAV ядра (система Opus не
//     играет), музыка - файлом;
//   * одна секунда - по приходу (seq, как хранилище ядра): альбом по порядку;
//   * client/mediaview, просмотр медиа чата - кто и когда, «2 из 3», шаги,
//     видео - превью и «смотреть», «повторить», ответ для ушедшего с экрана
//     не показывается; один файл без чата; имя для «сохранить».

#include <QtTest/QtTest>

#include <QtCore/QDir>
#include <QtCore/QTemporaryDir>

#include "chatmediamodel.h"
#include "chatmediaview.h"
#include "json/jsonread.h"
#include "log/log.h"
#include "mediaview.h"
#include "session.h"
#include "support/fake.h"
#include "support/listmirror.h"
#include "support/testutil.h"
#include "text/formats.h"
#include "wa/coreapi.h"
#include "wa/waclient.h"

using namespace wa;

namespace {

const char kChat[] = "79001234567@s.whatsapp.net";
const qint64 kBase = 1741777500;    // 12.03.2025, около полудня

QString chat()
{
    return QLatin1String(kChat);
}

QJsonObject item(const QString &id, const QString &kind, qint64 ts)
{
    QJsonObject m;
    m.insert(QStringLiteral("chat"), chat());
    m.insert(QStringLiteral("id"), id);
    m.insert(QStringLiteral("kind"), kind);
    m.insert(QStringLiteral("ts"), double(ts));
    m.insert(QStringLiteral("sender"), chat());
    m.insert(QStringLiteral("senderName"), QStringLiteral("Анна"));
    return m;
}

QJsonObject withMedia(QJsonObject m, const QJsonObject &media)
{
    m.insert(QStringLiteral("media"), media);
    return m;
}

// n фото от новых к старым: P<from+n-1> … P<from>.
QJsonArray photos(int from, int n)
{
    QJsonArray a;
    for (int i = from + n - 1; i >= from; --i)
        a.append(item(QStringLiteral("P%1").arg(i, 3, 10, QLatin1Char('0')), QStringLiteral("image"), kBase + i));
    return a;
}

QString pid(int i)
{
    return QStringLiteral("P%1").arg(i, 3, 10, QLatin1Char('0'));
}

QJsonObject messageEvent(const QString &type, const QJsonObject &m)
{
    QJsonObject e = testutil::event(type);
    e.insert(QStringLiteral("chat"), json::str(m, "chat"));
    e.insert(QStringLiteral("message"), m);
    return e;
}

} // namespace

class TestChatMedia : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void matches_data();
    void matches();
    void pagesInChunks();
    void rowRoles();
    void liveEvents();
    void loadUntilAndAll();
    void emptyThenFilled();
    void liveSameSecondBySeq();

    void viewTabsLoadWhenShown();
    void viewOpens();
    void viewDocumentFails();
    void viewVoiceAsWav();

    void galleryStepsAndCounter();
    void galleryRetry();
    void galleryDropsLeftItem();
    void galleryOpensOldItem();
    void singleFile();

private:
    void push(const QJsonObject &event);

    QScopedPointer<QTemporaryDir> dir_;
    QScopedPointer<WaSession> session_;
};

void TestChatMedia::initTestCase()
{
    qRegisterMetaType<QVector<int> >("QVector<int>");
    QString error;
    QVERIFY2(loadCore(&error), qPrintable(error));
}

void TestChatMedia::init()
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

void TestChatMedia::cleanup()
{
    session_.reset();
    Log::flush();
}

void TestChatMedia::push(const QJsonObject &event)
{
    QSignalSpy batch(session_->client(), SIGNAL(batchDone()));
    fake::push(event);
    QTRY_VERIFY(batch.count() >= 1);
}

// ----- модель -----

void TestChatMedia::matches_data()
{
    QTest::addColumn<QString>("kind");
    QTest::addColumn<QString>("messageKind");
    QTest::addColumn<QString>("text");
    QTest::addColumn<bool>("result");
    // media - фото, видео и GIF (стрелки просмотра); кружки - только у videos.
    QTest::newRow("media image") << "media" << "image" << "" << true;
    QTest::newRow("media video") << "media" << "video" << "" << true;
    QTest::newRow("media gif") << "media" << "gif" << "" << true;
    QTest::newRow("media sticker") << "media" << "sticker" << "" << false;
    QTest::newRow("media document") << "media" << "document" << "" << false;
    QTest::newRow("photos") << "photos" << "image" << "" << true;
    QTest::newRow("photos video") << "photos" << "video" << "" << false;
    QTest::newRow("videos ptv") << "videos" << "ptv" << "" << true;
    QTest::newRow("files") << "files" << "document" << "" << true;
    QTest::newRow("files image") << "files" << "image" << "" << false;
    QTest::newRow("audio ptt") << "audio" << "ptt" << "" << true;
    QTest::newRow("audio music") << "audio" << "audio" << "" << true;
    // Ссылки - как LIKE ядра: без учёта регистра, и www. без схемы.
    QTest::newRow("links http") << "links" << "text" << "see http://a.ru" << true;
    QTest::newRow("links HTTPS") << "links" << "text" << "HTTPS://A.RU" << true;
    QTest::newRow("links www") << "links" << "text" << "www.example.com" << true;
    QTest::newRow("links plain") << "links" << "text" << "просто текст" << false;
    QTest::newRow("links caption") << "links" << "image" << "http://a.ru" << false;
}

void TestChatMedia::matches()
{
    QFETCH(QString, kind);
    QFETCH(QString, messageKind);
    QFETCH(QString, text);
    QFETCH(bool, result);
    QJsonObject m = item(QStringLiteral("X"), messageKind, kBase);
    m.insert(QStringLiteral("text"), text);
    QCOMPARE(ChatMediaModel::matches(kind, m), result);
}

void TestChatMedia::pagesInChunks()
{
    // Sup: страницы по 60; у нас - вставками меньше 24 строк (правило моста).
    ChatMediaModel model(session_->client(), chat(), QStringLiteral("media"));
    ListMirror mirror(&model, ChatMediaModel::IdRole);
    QSignalSpy pages(&model, SIGNAL(pageLoaded()));
    fake::answer("wa_get_chat_media", QStringLiteral("\"beforeTs\":0,"), photos(41, 60));
    model.load();
    QVERIFY(model.loading());
    QTRY_COMPARE(pages.count(), 1);
    QCOMPARE(model.count(), 60);
    QVERIFY(model.hasMore());
    QVERIFY(!model.emptyShown());
    QCOMPARE(model.at(0).id, pid(100));             // новые - первыми
    QJsonObject q = fake::lastRequest("wa_get_chat_media");
    QCOMPARE(json::str(q, "chat"), chat());
    QCOMPARE(json::str(q, "kind"), QStringLiteral("media"));
    QCOMPARE(int(json::num(q, "limit")), int(ChatMediaModel::kPage));
    QCOMPARE(mirror.stats().bridgeResets(), 0);
    QVERIFY(mirror.stats().maxBlock < 24);
    QCOMPARE(mirror.stats().inserts, 3);
    // Повторный load - ничего.
    model.load();
    QCOMPARE(fake::count("wa_get_chat_media"), 1);

    // Следующая - старше последней строки; короткая - больше нет.
    fake::answer("wa_get_chat_media", fake::key("beforeId", pid(41)), photos(31, 10));
    model.loadMore();
    QTRY_COMPARE(pages.count(), 2);
    QCOMPARE(model.count(), 70);
    QVERIFY(!model.hasMore());
    q = fake::lastRequest("wa_get_chat_media");
    QCOMPARE(json::num(q, "beforeTs"), kBase + 41);
    model.loadMore();
    QTest::qWait(30);
    QCOMPARE(fake::count("wa_get_chat_media"), 2);
    QCOMPARE(mirror.verify(), QString());
}

void TestChatMedia::rowRoles()
{
    ChatMediaModel files(session_->client(), chat(), QStringLiteral("files"));
    QJsonObject media;
    media.insert(QStringLiteral("fileName"), QStringLiteral("отчёт.pdf"));
    media.insert(QStringLiteral("size"), 1258291);
    QJsonObject doc = withMedia(item(QStringLiteral("D1"), QStringLiteral("document"), kBase), media);
    doc.insert(QStringLiteral("fromMe"), true);
    QJsonObject noName = item(QStringLiteral("D2"), QStringLiteral("document"), kBase - 10);
    fake::answer("wa_get_chat_media", fake::key("kind", QStringLiteral("files")), QJsonArray() << doc << noName);
    files.load();
    QTRY_COMPARE(files.count(), 2);
    QModelIndex at = files.index(0);
    const QString day = text::fromUnix(kBase).toString(QStringLiteral("dd.MM.yyyy"));
    QCOMPARE(files.data(at, ChatMediaModel::TitleRole).toString(), QStringLiteral("отчёт.pdf"));
    QCOMPARE(files.data(at, ChatMediaModel::DetailRole).toString(), day + QStringLiteral(" · 1,2 МБ"));
    QCOMPARE(files.data(at, ChatMediaModel::WhoRole).toString(), QStringLiteral("Вы"));
    QCOMPARE(files.data(at, ChatMediaModel::StampRole).toString(), text::stamp(kBase));
    QCOMPARE(files.data(at, ChatMediaModel::GlyphRole).toString(), QString(QChar(0xE160)));
    QCOMPARE(files.data(files.index(1), ChatMediaModel::TitleRole).toString(), QStringLiteral("Документ"));
    QCOMPARE(files.data(files.index(1), ChatMediaModel::WhoRole).toString(), QStringLiteral("Анна"));
    // Роль model - сама модель (плитке нужны байты превью).
    QCOMPARE(files.data(at, ChatMediaModel::ModelRole).value<QObject *>(), static_cast<QObject *>(&files));
    // Кольцо и неудача - в подробностях.
    files.setBusy(QStringLiteral("D1"), true);
    QVERIFY(files.data(at, ChatMediaModel::DetailRole).toString().endsWith(QStringLiteral(" · качается…")));
    files.setBusy(QStringLiteral("D1"), false);
    files.setFailed(QStringLiteral("D1"), true);
    QVERIFY(files.data(at, ChatMediaModel::DetailRole).toString().endsWith(QStringLiteral(" · не скачалось")));
    const int version = files.at(0).version;
    files.setMediaPath(QStringLiteral("D1"), QStringLiteral("C:\\d1.pdf"));
    QVERIFY(!files.at(0).failed);
    QVERIFY(files.at(0).version != version);

    ChatMediaModel audio(session_->client(), chat(), QStringLiteral("audio"));
    QJsonObject voiceMedia;
    voiceMedia.insert(QStringLiteral("seconds"), 42);
    fake::answer("wa_get_chat_media", fake::key("kind", QStringLiteral("audio")),
                 QJsonArray() << withMedia(item(QStringLiteral("A1"), QStringLiteral("ptt"), kBase), voiceMedia));
    audio.load();
    QTRY_COMPARE(audio.count(), 1);
    QCOMPARE(audio.data(audio.index(0), ChatMediaModel::TitleRole).toString(), QStringLiteral("Голосовое сообщение"));
    QCOMPARE(audio.data(audio.index(0), ChatMediaModel::DetailRole).toString(), day + QStringLiteral(" · 0:42"));

    // Ссылки: первая в тексте, www. - с http:// (Sup firstLink); остальной
    // текст - в подробностях.
    ChatMediaModel links(session_->client(), chat(), QStringLiteral("links"));
    QJsonObject l1 = item(QStringLiteral("L1"), QStringLiteral("text"), kBase);
    l1.insert(QStringLiteral("text"), QStringLiteral("смотри www.example.com/a и http://b.ru"));
    QJsonObject l2 = item(QStringLiteral("L2"), QStringLiteral("text"), kBase - 1);
    l2.insert(QStringLiteral("text"), QStringLiteral("https://c.ru/x"));
    fake::answer("wa_get_chat_media", fake::key("kind", QStringLiteral("links")), QJsonArray() << l1 << l2);
    links.load();
    QTRY_COMPARE(links.count(), 2);
    QCOMPARE(links.data(links.index(0), ChatMediaModel::LinkRole).toString(), QStringLiteral("http://www.example.com/a"));
    QCOMPARE(links.data(links.index(0), ChatMediaModel::TitleRole).toString(), QStringLiteral("http://www.example.com/a"));
    QCOMPARE(links.data(links.index(0), ChatMediaModel::DetailRole).toString(),
             day + QStringLiteral(" · смотри www.example.com/a и http://b.ru"));
    QCOMPARE(links.data(links.index(1), ChatMediaModel::DetailRole).toString(), day);

    // Видео - длительность на плитке, GIF - «GIF».
    ChatMediaModel gallery(session_->client(), chat(), QStringLiteral("media"));
    QJsonObject videoMedia;
    videoMedia.insert(QStringLiteral("seconds"), 75);
    fake::answer("wa_get_chat_media", fake::key("kind", QStringLiteral("media")),
                 QJsonArray() << withMedia(item(QStringLiteral("V1"), QStringLiteral("video"), kBase), videoMedia)
                              << item(QStringLiteral("G1"), QStringLiteral("gif"), kBase - 1)
                              << item(QStringLiteral("P1"), QStringLiteral("image"), kBase - 2));
    gallery.load();
    QTRY_COMPARE(gallery.count(), 3);
    QCOMPARE(gallery.data(gallery.index(0), ChatMediaModel::DurationRole).toString(), QStringLiteral("1:15"));
    QCOMPARE(gallery.data(gallery.index(1), ChatMediaModel::DurationRole).toString(), QStringLiteral("GIF"));
    QCOMPARE(gallery.data(gallery.index(2), ChatMediaModel::DurationRole).toString(), QString());
}

void TestChatMedia::liveEvents()
{
    ChatMediaModel model(session_->client(), chat(), QStringLiteral("media"));
    // До первой страницы события не нужны: она их и так принесёт.
    push(messageEvent(QStringLiteral("message"), item(QStringLiteral("EARLY"), QStringLiteral("image"), kBase + 500)));
    QCOMPARE(model.count(), 0);
    fake::answer("wa_get_chat_media", QString(), photos(41, 60));
    model.load();
    QTRY_COMPARE(model.count(), 60);
    ListMirror mirror(&model, ChatMediaModel::IdRole);

    // Новое того же вида - сверху; другого вида и другого чата - мимо.
    push(messageEvent(QStringLiteral("message"), item(QStringLiteral("NEW"), QStringLiteral("video"), kBase + 1000)));
    QCOMPARE(model.at(0).id, QStringLiteral("NEW"));
    push(messageEvent(QStringLiteral("message"), item(QStringLiteral("TXT"), QStringLiteral("text"), kBase + 1001)));
    QJsonObject other = item(QStringLiteral("OTHER"), QStringLiteral("image"), kBase + 1002);
    other.insert(QStringLiteral("chat"), QStringLiteral("79009999999@s.whatsapp.net"));
    push(messageEvent(QStringLiteral("message"), other));
    QCOMPARE(model.count(), 61);
    // Старше загруженного, пока есть ещё страницы, - придёт с ними.
    push(messageEvent(QStringLiteral("message"), item(QStringLiteral("OLD"), QStringLiteral("image"), kBase)));
    QCOMPARE(model.count(), 61);

    // Правка - на месте: путь, если в событии его нет, остаётся.
    model.setMediaPath(pid(90), QStringLiteral("C:\\p90.jpg"));
    const QHash<QString, int> before = mirror.serials();
    QJsonObject edited = item(pid(90), QStringLiteral("image"), kBase + 90);
    edited.insert(QStringLiteral("text"), QStringLiteral("подпись"));
    push(messageEvent(QStringLiteral("message_update"), edited));
    QCOMPARE(model.find(pid(90))->text, QStringLiteral("подпись"));
    QCOMPARE(model.find(pid(90))->path, QStringLiteral("C:\\p90.jpg"));
    QCOMPARE(mirror.reinsertedSince(before), QStringList());

    // Удалено у всех (стало revoked) - прочь; удалено у меня - прочь.
    push(messageEvent(QStringLiteral("message_update"), item(pid(80), QStringLiteral("revoked"), kBase + 80)));
    QVERIFY(model.find(pid(80)) == nullptr);
    QJsonObject del = testutil::event(QStringLiteral("message_delete"));
    del.insert(QStringLiteral("chat"), chat());
    del.insert(QStringLiteral("id"), pid(70));
    push(del);
    QVERIFY(model.find(pid(70)) == nullptr);
    QCOMPARE(model.count(), 59);
    QCOMPARE(mirror.stats().bridgeResets(), 0);
    QCOMPARE(mirror.verify(), QString());
}

void TestChatMedia::loadUntilAndAll()
{
    // Просмотр открыли на старом фото: страницы, пока его нет среди строк.
    ChatMediaModel model(session_->client(), chat(), QStringLiteral("media"));
    QSignalSpy pages(&model, SIGNAL(pageLoaded()));
    fake::answer("wa_get_chat_media", QStringLiteral("\"beforeTs\":0,"), photos(141, 60));
    fake::answer("wa_get_chat_media", fake::key("beforeId", pid(141)), photos(81, 60));
    fake::answer("wa_get_chat_media", fake::key("beforeId", pid(81)), photos(21, 60));
    fake::answer("wa_get_chat_media", fake::key("beforeId", pid(21)), photos(1, 20));
    model.loadUntil(pid(100));
    QTRY_COMPARE(pages.count(), 1);
    QCOMPARE(fake::count("wa_get_chat_media"), 2);
    QVERIFY(model.indexOf(pid(100)) >= 0);
    QVERIFY(model.hasMore());
    // Уже среди строк - сразу.
    model.loadUntil(pid(150));
    QCOMPARE(pages.count(), 2);
    QCOMPARE(fake::count("wa_get_chat_media"), 2);
    // Все - до короткой страницы.
    model.loadAll();
    QTRY_COMPARE(pages.count(), 3);
    QCOMPARE(model.count(), 200);
    QVERIFY(!model.hasMore());
    QCOMPARE(fake::count("wa_get_chat_media"), 4);
    // Нет такого вовсе - страниц больше нет, ответ сразу.
    model.loadUntil(QStringLiteral("NOPE"));
    QCOMPARE(pages.count(), 4);
}

void TestChatMedia::emptyThenFilled()
{
    ChatMediaModel model(session_->client(), chat(), QStringLiteral("files"));
    QVERIFY(!model.emptyShown());                   // ещё не грузили - не «пусто»
    model.load();
    QTRY_VERIFY(model.loaded());
    QVERIFY(model.emptyShown());
    QSignalSpy shown(&model, SIGNAL(loadingChanged()));
    push(messageEvent(QStringLiteral("message"), item(QStringLiteral("D1"), QStringLiteral("document"), kBase)));
    QCOMPARE(model.count(), 1);
    QVERIFY(!model.emptyShown());
    QCOMPARE(shown.count(), 1);
}

// ----- страница медиа чата -----

void TestChatMedia::viewTabsLoadWhenShown()
{
    QScopedPointer<ChatMediaView> view(session_->createChatMediaView(chat()));
    QTest::qWait(30);
    QCOMPARE(fake::count("wa_get_chat_media"), 0);   // ни одна вкладка ещё не показана
    view->activate(ChatMediaView::MediaTab);
    QTRY_VERIFY(view->media()->loaded());
    QCOMPARE(fake::count("wa_get_chat_media"), 1);
    view->activate(ChatMediaView::LinksTab);
    QTRY_VERIFY(view->links()->loaded());
    QCOMPARE(json::str(fake::lastRequest("wa_get_chat_media"), "kind"), QStringLiteral("links"));
    view->activate(ChatMediaView::MediaTab);         // уже читана
    QTest::qWait(30);
    QCOMPARE(fake::count("wa_get_chat_media"), 2);
    QCOMPARE(view->model(ChatMediaView::FilesTab), view->files());
    QCOMPARE(view->model(ChatMediaView::AudioTab), view->audio());
}

void TestChatMedia::viewOpens()
{
    QScopedPointer<ChatMediaView> view(session_->createChatMediaView(chat()));
    fake::answer("wa_get_chat_media", fake::key("kind", QStringLiteral("media")),
                 QJsonArray() << item(QStringLiteral("V1"), QStringLiteral("video"), kBase)
                              << item(QStringLiteral("P1"), QStringLiteral("image"), kBase - 1));
    QJsonObject link = item(QStringLiteral("L1"), QStringLiteral("text"), kBase);
    link.insert(QStringLiteral("text"), QStringLiteral("www.example.com"));
    fake::answer("wa_get_chat_media", fake::key("kind", QStringLiteral("links")), QJsonArray() << link);
    fake::answer("wa_get_chat_media", fake::key("kind", QStringLiteral("files")),
                 QJsonArray() << item(QStringLiteral("D1"), QStringLiteral("document"), kBase));
    view->activate(ChatMediaView::MediaTab);
    view->activate(ChatMediaView::LinksTab);
    view->activate(ChatMediaView::FilesTab);
    QTRY_COMPARE(view->files()->count(), 1);
    QTRY_COMPARE(view->media()->count(), 2);
    QTRY_COMPARE(view->links()->count(), 1);

    QSignalSpy photo(view.data(), SIGNAL(photoRequested(QString)));
    QSignalSpy video(view.data(), SIGNAL(videoRequested(QString)));
    QSignalSpy url(view.data(), SIGNAL(linkRequested(QString)));
    QSignalSpy document(view.data(), SIGNAL(documentReady(QString)));
    view->open(ChatMediaView::MediaTab, QStringLiteral("P1"));
    view->open(ChatMediaView::MediaTab, QStringLiteral("V1"));
    view->open(ChatMediaView::LinksTab, QStringLiteral("L1"));
    QCOMPARE(photo.count(), 1);
    QCOMPARE(video.count(), 1);
    QCOMPARE(url.count(), 1);
    QCOMPARE(url.at(0).at(0).toString(), QStringLiteral("http://www.example.com"));
    QCOMPARE(fake::count("wa_download_media"), 0);   // фото и видео качает просмотр

    // Документ - скачать (кольцо на строке) и отдать системе; скачанный - сразу.
    fake::answer("wa_download_media", chat() + QStringLiteral("\tD1"), QByteArray("C:\\wa\\d1.pdf"));
    ::fake_hold("wa_download_media", 1);
    view->open(ChatMediaView::FilesTab, QStringLiteral("D1"));
    QVERIFY(view->files()->at(0).busy);
    QTRY_COMPARE(::fake_held_calls("wa_download_media"), 1);
    view->open(ChatMediaView::FilesTab, QStringLiteral("D1"));      // качается - второй раз не просим
    ::fake_hold("wa_download_media", 0);
    QTRY_COMPARE(document.count(), 1);
    QCOMPARE(document.at(0).at(0).toString(), QStringLiteral("C:\\wa\\d1.pdf"));
    QVERIFY(!view->files()->at(0).busy);
    QCOMPARE(fake::count("wa_download_media"), 1);
    view->open(ChatMediaView::FilesTab, QStringLiteral("D1"));
    QCOMPARE(document.count(), 2);
    QCOMPARE(fake::count("wa_download_media"), 1);
}

void TestChatMedia::liveSameSecondBySeq()
{
    // Строки от новых к старым: в одной секунде новее - то, что пришло позже
    // (seq), а не «больший» случайный id; без seq - новее всех своей секунды.
    ChatMediaModel model(session_->client(), chat(), QStringLiteral("photos"));
    QJsonObject a = item(QStringLiteral("3EB0FF"), QStringLiteral("image"), kBase + 5);
    a.insert(QStringLiteral("seq"), 10.0);
    QJsonObject old = item(QStringLiteral("ZZOLD"), QStringLiteral("image"), kBase);
    old.insert(QStringLiteral("seq"), 2.0);
    fake::answer("wa_get_chat_media", QString(), QJsonArray() << a << old);
    model.load();
    QTRY_COMPARE(model.count(), 2);
    QJsonObject b = item(QStringLiteral("3EB000"), QStringLiteral("image"), kBase + 5);
    b.insert(QStringLiteral("seq"), 11.0);
    push(messageEvent(QStringLiteral("message"), b));
    QCOMPARE(model.at(0).id, QStringLiteral("3EB000"));       // пришло позже - выше
    QJsonObject early = item(QStringLiteral("BAE5FF"), QStringLiteral("image"), kBase + 5);
    early.insert(QStringLiteral("seq"), 9.0);
    push(messageEvent(QStringLiteral("message"), early));
    QCOMPARE(model.at(2).id, QStringLiteral("BAE5FF"));       // раньше 3EB0FF - ниже его
    push(messageEvent(QStringLiteral("message"), item(QStringLiteral("000000"), QStringLiteral("image"), kBase + 5)));
    QCOMPARE(model.at(0).id, QStringLiteral("000000"));
    QCOMPARE(model.at(4).id, QStringLiteral("ZZOLD"));
}

void TestChatMedia::viewDocumentFails()
{
    QScopedPointer<ChatMediaView> view(session_->createChatMediaView(chat()));
    fake::answer("wa_get_chat_media", QString(), QJsonArray() << item(QStringLiteral("D1"), QStringLiteral("document"), kBase));
    view->activate(ChatMediaView::FilesTab);
    QTRY_COMPARE(view->files()->count(), 1);
    fake::fail("wa_download_media", QString(), QStringLiteral("media download: HTTP 410"));
    QSignalSpy failed(view.data(), SIGNAL(failed(QString,QString)));
    view->open(ChatMediaView::FilesTab, QStringLiteral("D1"));
    QTRY_COMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("Документ не открыть"));
    QCOMPARE(failed.at(0).at(1).toString(), QStringLiteral("media download: HTTP 410"));
    QVERIFY(view->files()->at(0).failed);
    QVERIFY(view->files()->data(view->files()->index(0), ChatMediaModel::DetailRole).toString()
                .endsWith(QStringLiteral("не скачалось")));
    // Снова - «не скачалось» гаснет, пока качается.
    fake::answer("wa_download_media", QString(), QByteArray("C:\\wa\\d1.pdf"));
    view->open(ChatMediaView::FilesTab, QStringLiteral("D1"));
    QVERIFY(!view->files()->at(0).failed);
    QTRY_COMPARE(view->files()->at(0).path, QStringLiteral("C:\\wa\\d1.pdf"));
}

void TestChatMedia::viewVoiceAsWav()
{
    // «аудио»: голосовое (ptt, Ogg/Opus) системе не отдать - ни 8.1, ни
    // «десятка» его не играют: отдаётся WAV ядра (wa_voice_wav), как
    // проигрывателю чата; строка - по-прежнему без файла (WAV - не он).
    QScopedPointer<ChatMediaView> view(session_->createChatMediaView(chat()));
    QJsonObject voiceMedia;
    voiceMedia.insert(QStringLiteral("mime"), QStringLiteral("audio/ogg; codecs=opus"));
    QJsonObject musicMedia;
    musicMedia.insert(QStringLiteral("mime"), QStringLiteral("audio/mpeg"));
    fake::answer("wa_get_chat_media", QString(),
                 QJsonArray() << withMedia(item(QStringLiteral("V1"), QStringLiteral("ptt"), kBase + 1), voiceMedia)
                              << withMedia(item(QStringLiteral("A1"), QStringLiteral("audio"), kBase), musicMedia));
    view->activate(ChatMediaView::AudioTab);
    QTRY_COMPARE(view->audio()->count(), 2);
    QSignalSpy document(view.data(), SIGNAL(documentReady(QString)));
    fake::answer("wa_voice_wav", QString(), QByteArray("C:\\wa\\media\\v1.wav"));
    view->open(ChatMediaView::AudioTab, QStringLiteral("V1"));
    QTRY_COMPARE(document.count(), 1);
    QCOMPARE(document.at(0).at(0).toString(), QStringLiteral("C:\\wa\\media\\v1.wav"));
    QCOMPARE(fake::lastCall("wa_voice_wav"), chat() + QStringLiteral("	V1"));
    QCOMPARE(fake::count("wa_download_media"), 0);
    QCOMPARE(view->audio()->find(QStringLiteral("V1"))->path, QString());
    // Музыка (mp3) - файлом, как документ.
    fake::answer("wa_download_media", QString(), QByteArray("C:\\wa\\media\\a1.mp3"));
    view->open(ChatMediaView::AudioTab, QStringLiteral("A1"));
    QTRY_COMPARE(document.count(), 2);
    QCOMPARE(document.at(1).at(0).toString(), QStringLiteral("C:\\wa\\media\\a1.mp3"));
    QCOMPARE(fake::count("wa_voice_wav"), 1);
    // WAV не вышел - «Не воспроизвести».
    QSignalSpy failed(view.data(), SIGNAL(failed(QString,QString)));
    fake::fail("wa_voice_wav", QString(), QStringLiteral("not an opus file"));
    view->open(ChatMediaView::AudioTab, QStringLiteral("V1"));
    QTRY_COMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("Не воспроизвести"));
    QVERIFY(view->audio()->find(QStringLiteral("V1"))->failed);
}

// ----- просмотр медиа чата -----

void TestChatMedia::galleryStepsAndCounter()
{
    // Sup MediaPage: список от новых к старым, «старше» - +1, «N of M».
    QJsonObject p3 = item(QStringLiteral("P3"), QStringLiteral("image"), kBase + 3);
    p3.insert(QStringLiteral("text"), QStringLiteral("*море*"));
    QJsonObject v2 = item(QStringLiteral("V2"), QStringLiteral("video"), kBase + 2);
    QJsonObject p1 = item(QStringLiteral("P1"), QStringLiteral("image"), kBase + 1);
    p1.insert(QStringLiteral("fromMe"), true);
    fake::answer("wa_get_chat_media", QString(), QJsonArray() << p3 << v2 << p1);
    fake::answer("wa_get_message", QString(), p3);
    fake::answer("wa_download_media", QStringLiteral("\tP3"), QByteArray("C:\\wa\\p3.jpg"));
    fake::answer("wa_download_media", QStringLiteral("\tP1"), QByteArray("C:\\wa\\p1.jpg"));
    QScopedPointer<MediaView> view(session_->createMediaView(chat(), QStringLiteral("P3")));
    QSignalSpy ready(view.data(), SIGNAL(photoReady()));
    QSignalSpy shown(view.data(), SIGNAL(shown()));
    view->openGallery();
    QTRY_COMPARE(ready.count(), 1);
    QTRY_COMPARE(view->counter(), QStringLiteral("3 из 3"));
    QVERIFY(view->headerShown());
    QCOMPARE(view->who(), QStringLiteral("Анна"));
    QCOMPARE(view->stamp(), text::stamp(kBase + 3));
    QCOMPARE(view->caption(), QStringLiteral("море"));
    QCOMPARE(view->path(), QStringLiteral("C:\\wa\\p3.jpg"));
    QVERIFY(view->canStepOlder());
    QVERIFY(!view->canStepNewer());
    QCOMPARE(view->state(), int(MediaView::Loading));
    view->photoShown();
    QCOMPARE(view->state(), int(MediaView::Done));
    QVERIFY(!view->canRetry());

    // Видео: превью и «смотреть», не качается.
    QCOMPARE(view->backParameter(), chat() + QStringLiteral("\nP3"));
    view->stepOlder();
    QCOMPARE(shown.count(), 1);
    QCOMPARE(view->id(), QStringLiteral("V2"));
    // «смотреть» -> VideoPage -> «назад»: просмотр открывается здесь же, у V2.
    QCOMPARE(view->backParameter(), chat() + QStringLiteral("\nV2"));
    QVERIFY(view->videoShown());
    QVERIFY(!view->waiting());
    QCOMPARE(view->stateGlyph(), QString());
    QCOMPARE(view->counter(), QStringLiteral("2 из 3"));
    QCOMPARE(view->path(), QString());
    QTest::qWait(30);
    QCOMPARE(fake::count("wa_download_media"), 1);

    view->stepOlder();
    QCOMPARE(view->id(), QStringLiteral("P1"));
    QCOMPARE(view->who(), QStringLiteral("Вы"));
    QCOMPARE(view->counter(), QStringLiteral("1 из 3"));
    QVERIFY(!view->canStepOlder());
    QVERIFY(view->canStepNewer());
    QTRY_COMPARE(ready.count(), 2);
    QCOMPARE(view->path(), QStringLiteral("C:\\wa\\p1.jpg"));
    view->stepOlder();                               // дальше некуда
    QCOMPARE(view->id(), QStringLiteral("P1"));
    // Имя для «сохранить» - по времени сообщения.
    QCOMPARE(view->saveName(), QStringLiteral("WhatsApp ")
             + text::fromUnix(kBase + 1).toString(QStringLiteral("yyyy-MM-dd HH.mm.ss")) + QStringLiteral(".jpg"));

    view->stepNewer();
    view->stepNewer();
    QCOMPARE(view->id(), QStringLiteral("P3"));
    QVERIFY(!view->videoShown());
}

void TestChatMedia::galleryRetry()
{
    QJsonObject p1 = item(QStringLiteral("P1"), QStringLiteral("image"), kBase);
    p1.insert(QStringLiteral("text"), QStringLiteral("подпись"));
    fake::answer("wa_get_chat_media", QString(), QJsonArray() << p1);
    fake::answer("wa_get_message", QString(), p1);
    fake::fail("wa_download_media", QString(), QStringLiteral("media gone (410)"));
    QScopedPointer<MediaView> view(session_->createMediaView(chat(), QStringLiteral("P1")));
    view->openGallery();
    QTRY_COMPARE(view->state(), int(MediaView::Failed));
    QVERIFY(!view->waiting());
    QVERIFY(view->canRetry());
    QCOMPARE(view->stateGlyph(), QString(QChar(0xE117)));
    QCOMPARE(view->stateText(), QStringLiteral("повторить"));
    QCOMPARE(view->caption(), QStringLiteral("Фотографию не получить: media gone (410)"));
    QTRY_VERIFY(view->gallery()->find(QStringLiteral("P1")) != nullptr);
    QTRY_VERIFY(view->gallery()->find(QStringLiteral("P1"))->failed);
    QCOMPARE(view->counter(), QString());            // одно - без «1 из 1»

    fake::answer("wa_download_media", QString(), QByteArray("C:\\wa\\p1.jpg"));
    QSignalSpy ready(view.data(), SIGNAL(photoReady()));
    view->retry();
    QCOMPARE(view->state(), int(MediaView::Loading));
    QCOMPARE(view->caption(), QStringLiteral("подпись"));
    QCOMPARE(view->stateGlyph(), QString());
    view->retry();                                   // уже качается - не второй раз
    QTRY_COMPARE(ready.count(), 1);
    QCOMPARE(fake::count("wa_download_media"), 2);
    view->photoShown();
    QCOMPARE(view->state(), int(MediaView::Done));
    QVERIFY(!view->gallery()->find(QStringLiteral("P1"))->failed);
    view->retry();
    QTest::qWait(30);
    QCOMPARE(fake::count("wa_download_media"), 2);
}

void TestChatMedia::galleryDropsLeftItem()
{
    // Ответ для фото, с которого ушли, на экран не попадает.
    QJsonArray list;
    list << item(QStringLiteral("P2"), QStringLiteral("image"), kBase + 2)
         << item(QStringLiteral("P1"), QStringLiteral("image"), kBase + 1);
    fake::answer("wa_get_chat_media", QString(), list);
    fake::answer("wa_get_message", QString(), list.at(0).toObject());
    fake::answer("wa_download_media", QStringLiteral("\tP2"), QByteArray("C:\\wa\\p2.jpg"));
    fake::answer("wa_download_media", QStringLiteral("\tP1"), QByteArray("C:\\wa\\p1.jpg"));
    QScopedPointer<MediaView> view(session_->createMediaView(chat(), QStringLiteral("P2")));
    ::fake_hold("wa_download_media", 1);
    view->openGallery();
    QTRY_COMPARE(::fake_held_calls("wa_download_media"), 1);
    QTRY_VERIFY(view->canStepOlder());
    view->stepOlder();
    QTRY_COMPARE(::fake_held_calls("wa_download_media"), 2);
    QSignalSpy ready(view.data(), SIGNAL(photoReady()));
    ::fake_hold("wa_download_media", 0);
    QTRY_COMPARE(ready.count(), 1);
    QTest::qWait(50);
    QCOMPARE(ready.count(), 1);
    QCOMPARE(view->id(), QStringLiteral("P1"));
    QCOMPARE(view->path(), QStringLiteral("C:\\wa\\p1.jpg"));
}

void TestChatMedia::galleryOpensOldItem()
{
    // Открыли на старом фото: шаги и счётчик - когда список дочитан до него
    // и до конца; само фото - сразу.
    fake::answer("wa_get_chat_media", QStringLiteral("\"beforeTs\":0,"), photos(41, 60));
    fake::answer("wa_get_chat_media", fake::key("beforeId", pid(41)), photos(11, 30));
    fake::answer("wa_get_message", QString(), item(pid(20), QStringLiteral("image"), kBase + 20));
    fake::answer("wa_download_media", QString(), QByteArray("C:\\wa\\p.jpg"));
    QScopedPointer<MediaView> view(session_->createMediaView(chat(), pid(20)));
    QSignalSpy items(view.data(), SIGNAL(itemChanged()));
    view->openGallery();
    QTRY_COMPARE(view->counter(), QStringLiteral("10 из 90"));
    QVERIFY(items.count() >= 1);
    QVERIFY(view->canStepOlder());
    QVERIFY(view->canStepNewer());
    QCOMPARE(fake::count("wa_get_chat_media"), 2);
}

void TestChatMedia::singleFile()
{
    // Большая аватарка сведений: файл без чата - ни шагов, ни подписи.
    QScopedPointer<MediaView> view(session_->createMediaView(chat(), QString()));
    QSignalSpy ready(view.data(), SIGNAL(photoReady()));
    view->openFile(QStringLiteral("C:\\wa\\avatar.jpg"));
    QCOMPARE(ready.count(), 1);
    QCOMPARE(view->path(), QStringLiteral("C:\\wa\\avatar.jpg"));
    QVERIFY(!view->headerShown());
    QVERIFY(!view->canStepOlder());
    QVERIFY(!view->canStepNewer());
    QCOMPARE(view->counter(), QString());
    QCOMPARE(view->backParameter(), QString());
    QCOMPARE(view->state(), int(MediaView::Done));
    QVERIFY(!view->canRetry());
    view->retry();
    QTest::qWait(30);
    QCOMPARE(fake::count("wa_download_media"), 0);
}

QTEST_GUILESS_MAIN(TestChatMedia)
#include "tst_chatmedia.moc"
