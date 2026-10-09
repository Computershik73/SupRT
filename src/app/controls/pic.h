#pragma once

// Картинка по пути к файлу - присоединённое свойство для Image:
//
//   <Image app:Pic.Side="116" app:Pic.Path="{Binding avatar}" />
//
// Модели отдают пути строками (роль не может вернуть ImageSource - мост
// возит только простые значения), а загрузка с размером и кэшем - в
// media/imageloader. Пустой путь - Source = null (останется силуэт под
// картинкой).
//
// Контейнеры списка переиспользуются: пока картинка разбирается, строка
// могла уехать к другому чату. Поэтому Source сбрасывается сразу при смене
// пути, а поздний ответ ставится, только если путь всё ещё тот же. Side -
// раньше Path в разметке: он читается в момент смены пути.
//
// Устроено как QtXaml::Q (мост, Q.h): свойства регистрируются при первом
// обращении, XamlTypeInfo.g.cpp находит их через pch.h. Но первое обращение
// должно быть раньше разбора страницы - App() трогает PathProperty и
// SideProperty: на ещё не зарегистрированное свойство разборщик XAML
// {Binding} не ставит («Failed to assign to property»).

namespace WhatsApp
{
    [Windows::Foundation::Metadata::WebHostHidden]
    public ref class Pic sealed : Windows::UI::Xaml::DependencyObject
    {
    public:
        static property Windows::UI::Xaml::DependencyProperty ^PathProperty
        {
            Windows::UI::Xaml::DependencyProperty ^get();
        }
        static property Windows::UI::Xaml::DependencyProperty ^SideProperty
        {
            Windows::UI::Xaml::DependencyProperty ^get();
        }
        static Platform::String ^GetPath(Windows::UI::Xaml::DependencyObject ^target);
        static void SetPath(Windows::UI::Xaml::DependencyObject ^target, Platform::String ^value);
        static int GetSide(Windows::UI::Xaml::DependencyObject ^target);
        static void SetSide(Windows::UI::Xaml::DependencyObject ^target, int value);

    private:
        static void OnPathChanged(Windows::UI::Xaml::DependencyObject ^target,
                                  Windows::UI::Xaml::DependencyPropertyChangedEventArgs ^e);
        static Windows::UI::Xaml::DependencyProperty ^s_pathProperty;
        static Windows::UI::Xaml::DependencyProperty ^s_sideProperty;
    };
}
