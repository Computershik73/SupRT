#pragma once

// Просмотр вложения - фото на весь экран и видео (Pages/PhotoPage.xaml.cs и
// Pages/VideoPage.xaml.cs C#-приложения без всего, что касается окна):
// DataContext страниц PhotoPage и VideoPage, свой на каждое открытие
// (WaSession::createMediaView; страница отпускает deleteLater).
//
// Здесь - что можно сказать словами: подпись, «Загрузка видео…», ошибки, и
// что взять у ядра: сообщение, файл (wa_download_media) или поток. Показ -
// дело страницы (картинка через app/media/imageloader, MediaElement, поток
// - app/media/remotestream); она же сообщает, чем кончилось у проигрывателя
// (playerOpened / playerFailed), а тексты для этого - здесь.
//
// Фото: подпись из сообщения (без разметки), потом файл - скачанный уже
// (ядро отдаёт его сразу) или скачиваемый сейчас. Ошибка любого шага -
// «Фотографию не получить: <причина>» вместо подписи, как в C#.
//
// Видео: сначала поток - смотреть, не дожидаясь закачки (wa/mediastream.h).
// Поток не открылся или размер ролика неизвестен (у старых сообщений
// бывает) - остаётся скачать целиком: «Загрузка видео…». GIF (kind "gif")
// крутится по кругу (looping). Поток закрывает close() - на своём потоке
// закрытий (wa::closeSource), не дожидаясь идущего чтения. Скачивание, ещё
// ждущее очереди, close() снимает (флаг alive): брошенный ролик не держит
// очередь вложений, в которой ждёт нажатое голосовое.
//
// Кольцо ожидания (waiting) гаснет, когда страница показала картинку или
// проигрыватель открыл ролик, и при любой ошибке.
//
// ===== ui1 (перенос из Sup: MediaPage.qml) =====
// Просмотр фото ходит по фото и видео чата (openGallery): список - медиа
// чата от новых к старым (ChatMediaModel, вид media; «старше» - +1, как у
// Sup), сверху - кто прислал и когда, «3 из 57» (Sup: count - index of
// count), кнопки «старше» / «новее» (stepOlder / stepNewer, can… - есть ли
// куда). Видео в нём - превью и «смотреть» (страница открывает VideoPage).
// Качается только то, что на экране: у каждого шага свой флаг alive, и
// ушедшее с экрана, если ещё ждало очереди, в ядро не идёт (Sup: соседи не
// качаются все разом). Состояние на экране (state): не скачано (большая
// кнопка ⤓), качается (кольцо), не вышло (кнопка «повторить» - retry, для
// старого фото после 403/410 и неудачной перезаливки телефоном), готово.
// Пока фото нет - превью из сообщения (thumb, разбирает страница).
// Файл целиком без чата (openFile, «file\n<путь>» - большая аватарка
// сведений): ни шагов, ни подписи.

#include <QtCore/QByteArray>
#include <QtCore/QJsonObject>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>

#include <memory>

#include "wa/waclient.h"

namespace wa {

class ChatMediaModel;
class StreamSource;

class MediaView : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString caption READ caption NOTIFY captionChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool waiting READ waiting NOTIFY waitingChanged)
    // ===== ui1: просмотр медиа чата =====
    Q_PROPERTY(QString who READ who NOTIFY itemChanged)
    Q_PROPERTY(QString stamp READ stamp NOTIFY itemChanged)
    Q_PROPERTY(QString counter READ counter NOTIFY itemChanged)
    Q_PROPERTY(bool headerShown READ headerShown NOTIFY itemChanged)
    Q_PROPERTY(bool canStepOlder READ canStepOlder NOTIFY itemChanged)
    Q_PROPERTY(bool canStepNewer READ canStepNewer NOTIFY itemChanged)
    Q_PROPERTY(bool videoShown READ videoShown NOTIFY itemChanged)
    Q_PROPERTY(bool canRetry READ canRetry NOTIFY stateChanged)
    Q_PROPERTY(QString stateGlyph READ stateGlyph NOTIFY stateChanged)
    Q_PROPERTY(QString stateText READ stateText NOTIFY stateChanged)
    // ===== /ui1 =====

public:
    // ui1: что с файлом на экране.
    enum State { NotLoaded = 0, Loading = 1, Failed = 2, Done = 3 };

    MediaView(WaClient *client, const QString &chat, const QString &id, QObject *parent = nullptr);
    ~MediaView();

    QString chat() const { return chat_; }
    QString id() const { return id_; }
    QString caption() const { return caption_; }
    QString status() const { return status_; }
    bool waiting() const { return waiting_; }
    // gif - по кругу.
    bool looping() const { return looping_; }
    // Скачанный файл (фото или видео целиком), когда он есть.
    QString path() const { return path_; }
    // Поток для проигрывателя (видео), когда он открыт; иначе пусто.
    std::shared_ptr<StreamSource> stream() const { return stream_; }

    // Фото: подпись, затем файл - сигнал photoReady.
    void openPhoto();
    // Видео: поток или, если нельзя, файл целиком - сигнал videoReady.
    void openVideo();
    // Страница уходит: поток в ядре - закрыть.
    void close();

    // Ответы страницы.
    void photoShown();
    // Проигрыватель открывает или подкачивает - кольцо видно.
    void playerBuffering(bool buffering);
    void playerOpened();
    void playerFailed(const QString &error);
    // Скачанный файл не открылся (StorageFile).
    void fileFailed(const QString &error);

    // ===== ui1: просмотр медиа чата =====
    // Фото на экране, и ходить по фото и видео чата.
    void openGallery();
    // Один файл без чата (большая аватарка).
    void openFile(const QString &path);
    QString who() const { return who_; }
    QString stamp() const { return stamp_; }
    QString counter() const;
    bool headerShown() const { return !chat_.isEmpty(); }
    bool canStepOlder() const;
    bool canStepNewer() const;
    // На экране видео: превью и «смотреть» (VideoPage).
    bool videoShown() const { return video_; }
    // Параметр перехода PhotoPage, открывающий просмотр там, где он сейчас
    // («чат\nid» того, что на экране): страница пишет его в свою запись
    // «назад», уходя вперёд (VideoPage), - возврат не начинает с первого фото.
    QString backParameter() const { return chat_.isEmpty() ? QString() : chat_ + QLatin1Char('\n') + id_; }
    int state() const { return state_; }
    bool canRetry() const { return state_ == Failed || state_ == NotLoaded; }
    QString stateGlyph() const;
    QString stateText() const;
    // Превью из сообщения (JPEG), пока файла нет.
    QByteArray thumb() const { return thumb_; }
    int width() const { return width_; }
    int height() const { return height_; }
    ChatMediaModel *gallery() const { return gallery_; }
    // Имя для «сохранить»: «WhatsApp 2026-03-12 14.05.jpg».
    QString saveName() const;
    Q_INVOKABLE void stepOlder();
    Q_INVOKABLE void stepNewer();
    // Скачать файл на экране снова (или впервые).
    Q_INVOKABLE void retry();
    // ===== /ui1 =====

Q_SIGNALS:
    void captionChanged();
    void statusChanged();
    void waitingChanged();
    void photoReady();
    // stream() или, если его нет, path().
    void videoReady();
    // ===== ui1 =====
    void itemChanged();
    void stateChanged();
    // На экране другое сообщение (шаг): картинку - снова (превью, файл).
    void shown();
    // ===== /ui1 =====

private:
    void setCaption(const QString &value);
    void setStatus(const QString &value);
    void setWaiting(bool value);
    void downloadVideo();
    // ui1
    void show(int index);
    void showMessage(const QJsonObject &m);
    void downloadShown();
    void setState(int value);
    void step(int by);

    WaClient *client_;
    QString chat_;
    QString id_;
    QString caption_;
    QString status_;
    bool waiting_;
    bool looping_;
    bool closed_;
    AliveFlag alive_;       // гаснет в close(): ждущие скачивания - не нужны
    QString path_;
    std::shared_ptr<StreamSource> stream_;

    // ui1
    ChatMediaModel *gallery_;   // медиа чата (нет - один файл или до openGallery)
    AliveFlag itemAlive_;       // у файла на экране: гаснет при шаге
    QString who_;
    QString stamp_;
    QByteArray thumb_;
    int width_;
    int height_;
    bool video_;
    int state_;
};

} // namespace wa
