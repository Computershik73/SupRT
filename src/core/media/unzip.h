#pragma once

// Распаковка без своей библиотеки: zip-архив стикера Lottie (.was) и сжатое
// gzip описание (.tgs Telegram, сжатые ответы CDN в Lovit) - то, что в C#
// делали ZipArchive и GZipStream (Core/Media/LottieAnimation.cs).
//
// zlib уже есть: Qt держит её внутри QtCore и экспортирует под приставкой
// z_ (z_inflateInit2_, z_inflate, z_inflateEnd - во всех наборах: Qt 5.6.3
// winphone_arm, 5.9.9 winrt_*, настольные), заголовок - QtZlib/zlib.h с
// Z_PREFIX. Вторая копия zlib в пакете не нужна, и импорт новой DLL на
// телефоне проверять не придётся.
//
// Из zip понимается то, что бывает у стикеров: центральный каталог в конце
// файла, записи «как есть» (метод 0) и deflate (метод 8), без zip64 и
// шифрования. Размеры берутся из каталога: у записей с дескриптором данных
// (бит 3) локальный заголовок их не знает.
//
// Предел распакованного (у стикеров - 4 МБ) проверяется и по заявленному
// размеру, и по ходу распаковки: испорченный или подложенный архив не
// развернётся в сотню мегабайт.

#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <QtCore/QVector>

namespace wa { namespace media {

struct ZipEntry {
    QString name;           // путь внутри архива, как записан (обычно UTF-8)
    quint16 method;         // 0 - как есть, 8 - deflate
    quint32 packedSize;
    quint32 size;           // распакованный, из каталога
    quint32 headerOffset;   // локальный заголовок записи

    ZipEntry() : method(0), packedSize(0), size(0), headerOffset(0) {}
};

// Похоже ли на zip («PK») / на gzip (1F 8B).
bool isZip(const QByteArray &data);
bool isGzip(const QByteArray &data);

// Записи центрального каталога. false - это не zip или каталог испорчен
// (error - чем).
bool zipEntries(const QByteArray &zip, QVector<ZipEntry> *entries, QString *error);

// Содержимое записи, не больше limit байт.
bool zipRead(const QByteArray &zip, const ZipEntry &entry, int limit, QByteArray *out, QString *error);

// gzip целиком (первый член), не больше limit байт.
bool gunzip(const QByteArray &data, int limit, QByteArray *out, QString *error);

}} // namespace wa::media
