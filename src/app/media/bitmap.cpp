#include "pch.h"
#include "media/bitmap.h"

#include <robuffer.h>

#include <cstring>

#include "media/webp.h"

using namespace Windows::Storage::Streams;
using namespace Windows::UI::Xaml::Media::Imaging;

namespace WhatsApp { namespace Bitmaps {

WriteableBitmap ^fromPixels(const wa::media::Pixels &pixels)
{
    if (pixels.isNull() || pixels.width <= 0 || pixels.height <= 0)
        return nullptr;
    WriteableBitmap ^bitmap = ref new WriteableBitmap(pixels.width, pixels.height);
    if (!fill(bitmap, pixels.bgra))
        return nullptr;
    return bitmap;
}

bool fill(WriteableBitmap ^bitmap, const QByteArray &bgra)
{
    if (bitmap == nullptr)
        return false;
    IBuffer ^buffer = bitmap->PixelBuffer;
    const unsigned int need = unsigned(bitmap->PixelWidth) * unsigned(bitmap->PixelHeight) * 4u;
    if (buffer == nullptr || unsigned(bgra.size()) < need || buffer->Capacity < need)
        return false;
    IBufferByteAccess *access = nullptr;
    if (FAILED(reinterpret_cast<IUnknown *>(buffer)->QueryInterface(__uuidof(IBufferByteAccess),
                                                                      reinterpret_cast<void **>(&access))))
        return false;
    byte *target = nullptr;
    const HRESULT got = access->Buffer(&target);
    if (SUCCEEDED(got) && target != nullptr)
        memcpy(target, bgra.constData(), need);
    access->Release();
    if (FAILED(got) || target == nullptr)
        return false;
    bitmap->Invalidate();
    return true;
}

}} // namespace WhatsApp::Bitmaps
