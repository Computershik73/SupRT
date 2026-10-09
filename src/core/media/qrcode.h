#pragma once

// QR-код входа: модули считает ядро (qrcodegen из BaileysCPP), картинку из
// них собирает app/ (controls/qrpicture: WriteableBitmap). Здесь - середина:
// модули с полями, уже в точках, чёрное на белом.
//
// Поля в четыре модуля обязательны - без них телефон код не находит (так же
// в Ui/QrImage.cs C#-приложения). wa_qr_encode - чистое вычисление, без сети
// и диска, поэтому зовётся прямо с потока окна, как в C#.

#include <QtCore/QByteArray>
#include <QtCore/QString>

namespace wa { namespace media {

// Картинка side x side точек, по байту на точку: 0 - чёрная, 255 - белая.
// Пусто, если ядро не загружено или код не построился.
QByteArray qrPixels(const QString &text, int modulePixels, int *side);

}} // namespace wa::media
