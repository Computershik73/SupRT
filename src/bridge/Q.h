#pragma once

// A public WinRT type lives under the namespace its .winmd is named after:
// that is how a type's metadata is found (RoResolveNamespace). The app's
// metadata is WhatsApp.winmd, so the bridge's one public type is
// WhatsApp.QtXaml.Q (EchoHelper's root namespace is QtXaml: QtXaml.Q there).
// As QtXaml.Q in WhatsApp.winmd it ran, but the Windows Phone 8.1 deployment
// tool refused the package: its "deployment optimization" gives every .winmd
// to crossgen, which could not load the type ("an assembly that's not valid").
namespace WhatsApp { namespace QtXaml
{
    // XAML entry point into Qt:
    //   <Page xmlns:q="using:WhatsApp.QtXaml" q:Q.Context="backend">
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
} }
