#pragma once

// Преобразователи значений для {Binding}. В WinRT XAML IValueConverter есть,
// но готовых нет ни одного (нет даже BooleanToVisibilityConverter), а мост
// своих не несёт. Подключены в App.xaml под этими же именами.
//
// Что приходит: свойство bool из Qt - коробкой IBox<bool> (qx::toXaml),
// QString - строкой (пустая строка в C++/CX - nullptr). ConverterParameter
// у видимостей - любое значение - переворачивает ответ.
//
// Модели и фасады при этом остаются готовыми для показа (тексты, числа
// прозрачности): преобразователи - только там, где роль сама не может стать
// нужным типом XAML (Visibility, кисть).

namespace WhatsApp
{
    // true - Visible.
    public ref class BoolToVisibility sealed : Windows::UI::Xaml::Data::IValueConverter
    {
    public:
        virtual Platform::Object ^Convert(Platform::Object ^value, Windows::UI::Xaml::Interop::TypeName targetType,
                                          Platform::Object ^parameter, Platform::String ^language);
        virtual Platform::Object ^ConvertBack(Platform::Object ^value, Windows::UI::Xaml::Interop::TypeName targetType,
                                              Platform::Object ^parameter, Platform::String ^language);
    };

    // Непустая строка - Visible.
    public ref class StringToVisibility sealed : Windows::UI::Xaml::Data::IValueConverter
    {
    public:
        virtual Platform::Object ^Convert(Platform::Object ^value, Windows::UI::Xaml::Interop::TypeName targetType,
                                          Platform::Object ^parameter, Platform::String ^language);
        virtual Platform::Object ^ConvertBack(Platform::Object ^value, Windows::UI::Xaml::Interop::TypeName targetType,
                                              Platform::Object ^parameter, Platform::String ^language);
    };

    // !bool.
    public ref class Not sealed : Windows::UI::Xaml::Data::IValueConverter
    {
    public:
        virtual Platform::Object ^Convert(Platform::Object ^value, Windows::UI::Xaml::Interop::TypeName targetType,
                                          Platform::Object ^parameter, Platform::String ^language);
        virtual Platform::Object ^ConvertBack(Platform::Object ^value, Windows::UI::Xaml::Interop::TypeName targetType,
                                              Platform::Object ^parameter, Platform::String ^language);
    };

    // true - PhoneAccentBrush, false - PhoneForegroundBrush: непрочитанный чат
    // в списке - превью цветом выделения, как у официального клиента.
    public ref class AccentWhenTrue sealed : Windows::UI::Xaml::Data::IValueConverter
    {
    public:
        virtual Platform::Object ^Convert(Platform::Object ^value, Windows::UI::Xaml::Interop::TypeName targetType,
                                          Platform::Object ^parameter, Platform::String ^language);
        virtual Platform::Object ^ConvertBack(Platform::Object ^value, Windows::UI::Xaml::Interop::TypeName targetType,
                                              Platform::Object ^parameter, Platform::String ^language);
    };
}
