#pragma once

// Картинки из файлов - разобранные в нужный размер и с кэшем (Core/Media/
// ImageLoader.cs C#-приложения, первая часть).
//
// Зачем свой загрузчик, а не Image.Source="ms-appdata:///local/...":
//   * размер: аватарка 116 точек в списке, а не файл целиком - BitmapImage
//     с DecodePixelWidth разбирает сразу в нужный размер, и сотня строк не
//     держит сотню полноразмерных картинок;
//   * свежесть: XAML кэширует картинки по адресу, а ядро держит аватарку под
//     одним именем на jid - сменившуюся аватарку по тому же адресу XAML не
//     перечитал бы; здесь forget(path) выбрасывает её из кэша;
//   * WebP (стикеры и их превью) BitmapImage не умеет вовсе: его разбирает
//     LovitWebP (core/media/webp) на рабочем потоке, сразу в размер, а
//     картинка из пикселей - WriteableBitmap (media/bitmap). Узнаётся по
//     заголовку RIFF....WEBP, а не по имени файла - как в C#; файл поэтому
//     читается целиком (FileIO.ReadBufferAsync, тоже как в C#).
//
// Кэш - LRU на 24 МБ, вес записи - side² · 4 байта (как в C#); ключ -
// «путь|размер». Разбор - по одному: на телефоне несколько разом - это
// скачок памяти, а не скорость. Одинаковые запросы, пока первый не готов,
// ждут его ответа, а не разбирают второй раз.
//
// Превью прямо из сообщения (JPEG в пару килобайт в его JSON) разбираются
// здесь же и в той же очереди «по одной» (fromBytes), но не кэшируются: они
// крошечные и живут в самом сообщении (ImageLoader.FromBytesAsync в C#).
//
// Только поток окна: и BitmapImage, и продолжения задач - на нём.

#include <QtCore/QByteArray>

#include <functional>

namespace WhatsApp {

class ImageLoader
{
public:
    typedef std::function<void (Windows::UI::Xaml::Media::ImageSource ^)> Done;

    // done - на потоке окна, сразу (из кэша) или позже; nullptr - не вышло.
    // side - ширина разбора в точках, 0 - как есть.
    static void load(Platform::String ^path, int side, const Done &done);
    // Картинка из байтов (превью из сообщения), без кэша.
    static void fromBytes(const QByteArray &data, int side, const Done &done);
    // Файл по этому пути сменился.
    static void forget(Platform::String ^path);
    // Памяти в обрез: отпустить половину кэша.
    static void trim();
};

} // namespace WhatsApp
