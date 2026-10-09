#include "pch.h"
#include "controls/qrpicture.h"

#include <robuffer.h>

#include "media/qrcode.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::Storage::Streams;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Interop;
using namespace Windows::UI::Xaml::Media::Imaging;

namespace
{
    const int kModulePixels = 6;

    WriteableBitmap ^render(String ^text)
    {
        int side = 0;
        const QByteArray gray = wa::media::qrPixels(qx::str(text), kModulePixels, &side);
        if (gray.isEmpty() || side <= 0)
            return nullptr;
        WriteableBitmap ^bitmap = ref new WriteableBitmap(side, side);
        IBuffer ^buffer = bitmap->PixelBuffer;
        IBufferByteAccess *access = nullptr;
        if (FAILED(reinterpret_cast<IUnknown *>(buffer)->QueryInterface(__uuidof(IBufferByteAccess),
                                                                          reinterpret_cast<void **>(&access))))
            return nullptr;
        byte *pixels = nullptr;
        access->Buffer(&pixels);
        // BGRA, непрозрачные.
        const int count = side * side;
        for (int i = 0; i < count; ++i) {
            const byte v = byte(gray.at(i));
            pixels[i * 4] = v;
            pixels[i * 4 + 1] = v;
            pixels[i * 4 + 2] = v;
            pixels[i * 4 + 3] = 255;
        }
        access->Release();
        bitmap->Invalidate();
        return bitmap;
    }
}

DependencyProperty ^QrPicture::s_textProperty = nullptr;

DependencyProperty ^QrPicture::TextProperty::get()
{
    if (!s_textProperty) {
        s_textProperty = DependencyProperty::RegisterAttached(
            L"Text", TypeName(String::typeid), TypeName(QrPicture::typeid),
            ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&QrPicture::OnTextChanged)));
    }
    return s_textProperty;
}

String ^QrPicture::GetText(DependencyObject ^target)
{
    return safe_cast<String ^>(target->GetValue(TextProperty));
}

void QrPicture::SetText(DependencyObject ^target, String ^value)
{
    target->SetValue(TextProperty, value);
}

void QrPicture::OnTextChanged(DependencyObject ^target, DependencyPropertyChangedEventArgs ^e)
{
    if (Windows::ApplicationModel::DesignMode::DesignModeEnabled)
        return;
    Image ^image = dynamic_cast<Image ^>(target);
    if (image == nullptr)
        return;
    String ^text = dynamic_cast<String ^>(e->NewValue);
    image->Source = text == nullptr || text->IsEmpty() ? nullptr : render(text);
}
