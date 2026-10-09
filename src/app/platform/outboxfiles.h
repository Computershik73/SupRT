#pragma once

// Файлы в папке исходящих (LocalState\wa\outbox): копия выбранного для
// отправки, пустой файл под запись с микрофона, свойства и превью видео
// (Core/Media/Outbox.cs и ChatPage.VideoThumbnailAsync C#-приложения).
//
// Зачем копия. Выбранный системой файл (StorageFile из выбора) приложение
// прочитать может, но пути, по которому его прочёл бы кто-то ещё, у него
// нет, а ядро читает вложение именно по пути. Копия в папке приложения такой
// путь даёт и становится «скачанным» файлом отправленного сообщения (ядро
// запоминает её путь). Имена - core/media/outbox.h: правило одно на всех.
//
// Превью видео ядро сделать не может (для этого видео надо разобрать), его
// даёт система: GetThumbnailAsync в 320 точек, в файл .jpg рядом. Длина и
// размеры - VideoProperties выбранного файла. Превью не вышло - не беда:
// отправится без него (как в C#), свойства не прочлись - не отправится.
//
// Всё асинхронно (WinRT), без ожиданий на потоке окна; ответы - на нём.

#include <functional>

#include <QtCore/QString>

namespace WhatsApp { namespace Outbox {

// path пусто - не вышло (error).
typedef std::function<void (const QString &path, const QString &error)> Copied;
// file nullptr - не вышло (error).
typedef std::function<void (Windows::Storage::StorageFile ^file, const QString &error)> Created;

struct VideoInfo
{
    qint64 seconds;
    int width;
    int height;
    QString thumbPath;      // пусто - превью нет
    QString error;          // не пусто - свойства не прочлись

    VideoInfo() : seconds(0), width(0), height(0) {}
};
typedef std::function<void (const VideoInfo &info)> VideoDone;

// Копия выбранного в папке исходящих: 12 знаков + расширение исходного.
void copy(Windows::Storage::StorageFile ^file, const Copied &done);
// Новый пустой файл там же (".wav", ".m4a", ".jpg").
void create(const QString &extension, const Created &done);
// Длина, ширина, высота и превью видео.
void videoInfo(Windows::Storage::StorageFile ^file, const VideoDone &done);

// Текст ошибки WinRT для диалога (без кода).
QString message(Platform::Exception ^e);

}} // namespace WhatsApp::Outbox
