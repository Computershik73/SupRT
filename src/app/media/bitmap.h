#pragma once

// Пиксели из core/ (BGRA с домноженной прозрачностью: LovitWebP, LovitLottie)
// - в картинку для XAML.
//
// WriteableBitmap - объект зависимостей: создать его и писать в его буфер
// можно только на потоке окна, поэтому разбор идёт на рабочем потоке, а сюда
// приходят уже готовые байты. Движущемуся стикеру поверхность нужна одна на
// всё время: кадр не создаёт новую картинку, а перезаписывает ту же (fill).

#include <QtCore/QByteArray>

namespace wa { namespace media {
struct Pixels;
}}

namespace WhatsApp { namespace Bitmaps {

// Картинка из готовых пикселей; nullptr - пустые.
Windows::UI::Xaml::Media::Imaging::WriteableBitmap ^fromPixels(const wa::media::Pixels &pixels);
// Перезаписать поверхность (width * height * 4 байта) и показать.
bool fill(Windows::UI::Xaml::Media::Imaging::WriteableBitmap ^bitmap, const QByteArray &bgra);

}} // namespace WhatsApp::Bitmaps
