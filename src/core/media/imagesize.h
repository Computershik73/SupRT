#pragma once

// Размер картинки по её заголовку - JPEG, PNG, GIF, BMP - без разбора
// самой картинки, и что из этого следует для разбора превью из сообщения
// (app/media/imageloader, ImageLoader::fromBytes).
//
// Превью (jpegThumbnail) кладёт в сообщение отправитель, и ядро отдаёт его
// как есть. Разбирать его «как есть» (без DecodePixelWidth) нельзя: файл в
// пару сотен байт может объявить 65535×65535, и система возьмёт под него
// гигабайты. Разбирать всегда в размер пузыря тоже плохо: BitmapImage с
// DecodePixelWidth растягивает и маленькое, а настоящее превью - это 32–100
// точек, и каждое заняло бы под полмегабайта вместо нескольких килобайт.
// Поэтому - по заголовку: не крупнее предела - как есть; крупнее - в предел
// по большей стороне (ширина или высота разбора, пропорции держит система);
// заявлено больше kMaxPreviewPixels - не разбираем вовсе (такого превью не
// бывает). Заголовок не прочитался - тоже не разбираем: превью WhatsApp -
// JPEG, а форматы, которых здесь нет (TIFF, JPEG XR, ICO), система разобрала
// бы любого заявленного размера.
//
// Кроме WebP: его разбор сам не растягивает и сам проверяет заявленное
// (media/webp.h) - ему только предел.

#include <QtCore/QByteArray>

namespace wa { namespace media {

enum { kMaxPreviewPixels = 4096 * 4096 };

// true - заголовок узнан, размеры - из него (оба больше нуля).
bool imageSize(const QByteArray &data, int *width, int *height);

// Как разбирать картинку из байтов не крупнее maxSide по большей стороне.
struct DecodeBox {
    bool refused;       // заявлен невозможный размер - не разбирать
    int pixelWidth;     // DecodePixelWidth (0 - не задавать)
    int pixelHeight;    // DecodePixelHeight (0 - не задавать)
    int width;          // что заявлено (0 - заголовок не узнан)
    int height;

    DecodeBox() : refused(false), pixelWidth(0), pixelHeight(0), width(0), height(0) {}
};

// maxSide 0 - без предела (но и тогда невозможный размер - отказ).
DecodeBox previewBox(const QByteArray &data, int maxSide);

}} // namespace wa::media
