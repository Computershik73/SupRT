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

#include <QtCore/QObject>
#include <QtCore/QString>

#include <memory>

#include "wa/waclient.h"

namespace wa {

class StreamSource;

class MediaView : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString caption READ caption NOTIFY captionChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool waiting READ waiting NOTIFY waitingChanged)

public:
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

Q_SIGNALS:
    void captionChanged();
    void statusChanged();
    void waitingChanged();
    void photoReady();
    // stream() или, если его нет, path().
    void videoReady();

private:
    void setCaption(const QString &value);
    void setStatus(const QString &value);
    void setWaiting(bool value);
    void downloadVideo();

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
};

} // namespace wa
