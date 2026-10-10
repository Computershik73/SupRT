#pragma once

// Стикеры панели смайлов (ui2, перенос из Sup: EmojiStickerPanel.qml,
// ChatMediaModel kind 6 - queries.cpp chatMedia): сначала избранные с
// телефона (новые первыми), потом стикеры, увиденные в чатах, - по одному на
// файл, новые первыми. Список собирает ядро (wa_get_stickers: без Lottie -
// нашими их не отправить - и без тех, чьего файла уже нет).
//
// Строка - путь к файлу WebP (XAML показывает его app:Pic.Path: WebP
// разбирает LovitWebP, движущийся - первым кадром, как превью Sup
// image://sticker), размеры, движется ли, избранный ли. Нажатие - номер
// строки (qx::rowOf) -> pathAt -> ChatSession::sendSticker.
//
// Список приходит одним ответом ядра целиком (до kLimit строк) - замена
// сбросом (правило моста: новая страница целиком - честный сброс).

#include <QtCore/QAbstractListModel>
#include <QtCore/QJsonArray>
#include <QtCore/QString>
#include <QtCore/QVector>

namespace wa {

struct StickerRow {
    QString path;       // файл WebP
    int width;
    int height;
    bool animated;
    bool favorite;      // из избранного телефона
    QString key;        // избранный: ключ в таблице стикеров ядра
    QString chat;       // увиденный в чате: его сообщение
    QString id;

    StickerRow() : width(0), height(0), animated(false), favorite(false) {}
    static StickerRow fromJson(const QJsonObject &o);
};

class StickerModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Role {
        PathRole = Qt::UserRole + 1,
        FavoriteRole,
        AnimatedRole
    };
    // Сколько просить у ядра (Sup: тот же предел панели).
    enum { kLimit = 60 };

    explicit StickerModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return rows_.size(); }
    bool isEmpty() const { return rows_.isEmpty(); }
    const StickerRow &at(int row) const { return rows_.at(row); }
    // Путь стикера строки row или пусто.
    QString pathAt(int row) const;
    // Ответ wa_get_stickers целиком; тот же список - ничего не трогает.
    void setRows(const QJsonArray &rows);

Q_SIGNALS:
    void countChanged();

private:
    QVector<StickerRow> rows_;
};

} // namespace wa
