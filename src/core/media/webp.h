#pragma once

// Неподвижный WebP через LovitWebP (Core/Media/WebPImage.cs C#-приложения,
// оттуда - из Lovit-WP). В WhatsApp WebP - это стикеры и часть их превью, а
// Windows Phone 8.1 такого формата не знает вовсе: ни BitmapDecoder, ни
// BitmapImage его не откроют.
//
// Разбор - сразу в размер показа (не крупнее maxSide по большей стороне):
// уменьшает сама библиотека по ходу разбора, и полной картинки в памяти не
// появляется ни на миг. Пиксели - BGRA с домноженной прозрачностью, как их
// ждёт WriteableBitmap (его соберёт app/: WinRT здесь нет).
//
// Разбор не трогает ни XAML, ни ядро - его можно звать с рабочего потока
// (так и делает app/media/imageloader: на потоке окна разбор стикера
// заметно дёргал бы прокрутку).
//
// Размер, заявленный в заголовке, проверяется до разбора: WebP приходит от
// отправителя (превью в сообщении, стикер), и крошечный файл без сжатия
// может объявить 16383×16383. Без сжатия libwebp держит всю картинку в
// памяти и при уменьшении (гигабайт), движущийся - два холста. Больше
// kMaxWebPPixels (движущийся - kMaxAnimatedWebPPixels) не разбираем вовсе:
// стикеры - 512×512, фото WhatsApp - до 1600 по стороне. Нехватка памяти
// посреди разбора - тоже «не вышло» (std::bad_alloc не уходит наружу), а
// буфер LovitWebP освобождается на любом пути.

#include <QtCore/QByteArray>

namespace wa { namespace media {

struct WebPApi;

enum {
    kMaxWebPPixels = 4096 * 4096,           // неподвижный: 64 МБ без сжатия
    kMaxAnimatedWebPPixels = 2048 * 2048    // движущийся: два холста по 16 МБ
};

struct Pixels {
    int width;
    int height;
    QByteArray bgra;    // width * height * 4

    Pixels() : width(0), height(0) {}
    bool isNull() const { return bgra.isEmpty(); }
};

// Заголовок RIFF....WEBP - без библиотеки (решить, кому разбирать).
bool isWebP(const QByteArray &data);

// Размер из заголовка (у движущегося - холст) читается, обе стороны больше
// нуля и точек не больше maxPixels.
bool webpSizeSane(const WebPApi *api, const QByteArray &data, qint64 maxPixels);

// Неподвижный кадр (у движущегося - первый). api - webpApi(); пусто, если
// библиотеки нет, размер не годится или разобрать не вышло. maxSide 0 - как
// есть.
Pixels decodeWebP(const WebPApi *api, const QByteArray &data, int maxSide);

}} // namespace wa::media
