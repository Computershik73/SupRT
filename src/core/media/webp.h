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

#include <QtCore/QByteArray>

namespace wa { namespace media {

struct WebPApi;

struct Pixels {
    int width;
    int height;
    QByteArray bgra;    // width * height * 4

    Pixels() : width(0), height(0) {}
    bool isNull() const { return bgra.isEmpty(); }
};

// Заголовок RIFF....WEBP - без библиотеки (решить, кому разбирать).
bool isWebP(const QByteArray &data);

// Неподвижный кадр (у движущегося - первый). api - webpApi(); пусто, если
// библиотеки нет или разобрать не вышло. maxSide 0 - как есть.
Pixels decodeWebP(const WebPApi *api, const QByteArray &data, int maxSide);

}} // namespace wa::media
