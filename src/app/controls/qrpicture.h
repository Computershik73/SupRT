#pragma once

// QR-код входа как картинка - присоединённое свойство для Image:
//
//   <Image app:QrPicture.Text="{Binding qr}" />
//
// Строку кода отдаёт WaSession (свойство qr, обновляется раз в ~20 с), точки -
// core/media/qrcode (модули ядра с полями в четыре модуля, по 6 точек на
// модуль, как в Ui/QrImage.cs C#), а здесь они ложатся в WriteableBitmap:
// чёрное на белом. Пустая строка - картинки нет.
//
// TextProperty регистрируется в App() - до разбора страницы входа, иначе
// {Binding} на нём не ставится (см. controls/pic.h).

namespace WhatsApp
{
    [Windows::Foundation::Metadata::WebHostHidden]
    public ref class QrPicture sealed : Windows::UI::Xaml::DependencyObject
    {
    public:
        static property Windows::UI::Xaml::DependencyProperty ^TextProperty
        {
            Windows::UI::Xaml::DependencyProperty ^get();
        }
        static Platform::String ^GetText(Windows::UI::Xaml::DependencyObject ^target);
        static void SetText(Windows::UI::Xaml::DependencyObject ^target, Platform::String ^value);

    private:
        static void OnTextChanged(Windows::UI::Xaml::DependencyObject ^target,
                                  Windows::UI::Xaml::DependencyPropertyChangedEventArgs ^e);
        static Windows::UI::Xaml::DependencyProperty ^s_textProperty;
    };
}
