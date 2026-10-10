#pragma once

// Поиск по тексту сообщений во всех чатах - DataContext MessageSearchPage,
// свой на каждое открытие (WaSession::createSearchView; страница отпускает
// deleteLater). Перенос SearchPage и SearchModel Sup.
//
// Ищет ядро (wa_search_messages: каждое слово - начало слова, без учёта
// регистра и в кириллице, ё = е; введённое - всегда просто текст), здесь -
// когда спрашивать и что показать:
//   * спрашивается через kDebounceMs после последней набранной буквы (Sup:
//     300 мс), ответ на устаревший запрос отбрасывается по номеру поколения;
//   * найденное - страницами по kPage, следующая - по прокрутке вниз
//     (beforeTs/beforeId последнего);
//   * пока строка пуста - недавние поиски (WaSession::searchHistory, последние
//     десять); нажатие ставит запрос обратно в строку. Запоминается то, что
//     отправили (Enter), и то, по чему открыли найденное (Sup: remember в
//     onReturnPressed и openHit).
// Найденное открывает страница: чат у этого сообщения (ChatPage с «jid\nid»).
//
// Строка найденного - как у Sup: чат и время, ниже текст одной строкой (в
// группе - «Иван: …», своё - «Вы: …»). Ключ строки - «чат\nid»: номер
// строки устаревает, ключ - нет.

#include <QtCore/QAbstractListModel>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QTimer>
#include <QtCore/QVector>

namespace wa {

class AvatarCache;
class WaSession;

struct SearchHit {
    QString chat;
    QString title;
    bool group;
    QString id;
    qint64 ts;
    bool fromMe;
    QString sender;
    QString senderName;
    QString kind;
    QString text;

    SearchHit() : group(false), ts(0), fromMe(false) {}
    static SearchHit fromJson(const QJsonObject &o);
    QString key() const { return chat + QLatin1Char('\n') + id; }
};

class SearchModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Role {
        KeyRole = Qt::UserRole + 1,
        TitleRole,
        TimeRole,
        TextRole,
        AvatarRole,
        PlaceholderRole
    };
    enum { kBulkChangeThreshold = 24, kChunkRows = kBulkChangeThreshold - 1 };

    SearchModel(AvatarCache *avatars, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return rows_.size(); }
    const SearchHit &at(int row) const { return rows_.at(row); }
    QString keyAt(int row) const;
    void setRows(const QVector<SearchHit> &rows);
    void append(const QVector<SearchHit> &rows);

Q_SIGNALS:
    void countChanged();

private:
    void onAvatar(const QString &jid);

    AvatarCache *avatars_;
    QVector<SearchHit> rows_;
};

class SearchView : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QStringList history READ history NOTIFY historyChanged)
    Q_PROPERTY(bool historyShown READ historyShown NOTIFY historyChanged)
    Q_PROPERTY(bool resultsShown READ resultsShown NOTIFY historyChanged)
    Q_PROPERTY(QString emptyText READ emptyText NOTIFY emptyTextChanged)
    Q_PROPERTY(bool canClearHistory READ historyShown NOTIFY historyChanged)
    Q_PROPERTY(SearchModel *results READ results CONSTANT)

public:
    enum { kDebounceMs = 300, kPage = 50 };

    SearchView(WaSession *session, const QString &query, QObject *parent = nullptr);

    QString query() const { return query_; }
    void setQuery(const QString &value);
    bool busy() const { return busy_; }
    QStringList history() const;
    bool historyShown() const;
    bool resultsShown() const { return !query_.trimmed().isEmpty(); }
    QString emptyText() const { return emptyText_; }
    SearchModel *results() const { return results_; }

    // Отправили (Enter): запомнить запрос.
    Q_INVOKABLE void submit();
    Q_INVOKABLE void clearHistory();
    // Открыли найденное: запрос - в недавние; ответ - «чат\nid» строки.
    QString open(int row);
    // Прокрутили к концу найденного: следующая страница.
    void loadMore();
    // Для тестов: пауза перед запросом.
    void setDebounce(int ms);

Q_SIGNALS:
    void queryChanged();
    void busyChanged();
    void historyChanged();
    void emptyTextChanged();

private:
    void run();
    void setBusy(bool value);
    void updateEmptyText();

    WaSession *session_;
    SearchModel *results_;
    QString query_;
    QString asked_;         // запрос, на который пришли строки results_
    bool busy_;
    bool more_;             // ещё страницы есть
    bool loadingMore_;
    int generation_;
    QString emptyText_;
    QTimer debounce_;
};

} // namespace wa
