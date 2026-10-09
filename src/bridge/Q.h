#pragma once

namespace QtXaml
{
    // XAML entry point into Qt:
    //   <Page xmlns:q="using:QtXaml" q:Q.Context="backend">
    // sets the element's DataContext to the QObject registered as "backend"
    // (qx::registerInstance / qx::registerType).
    [Windows::Foundation::Metadata::WebHostHidden]
    public ref class Q sealed : Windows::UI::Xaml::DependencyObject
    {
    public:
        static property Windows::UI::Xaml::DependencyProperty ^ContextProperty
        {
            Windows::UI::Xaml::DependencyProperty ^get();
        }
        static Platform::String ^GetContext(Windows::UI::Xaml::DependencyObject ^target);
        static void SetContext(Windows::UI::Xaml::DependencyObject ^target, Platform::String ^value);

    private:
        static void OnContextChanged(Windows::UI::Xaml::DependencyObject ^target,
                                     Windows::UI::Xaml::DependencyPropertyChangedEventArgs ^e);
        static Windows::UI::Xaml::DependencyProperty ^s_contextProperty;
    };
}
