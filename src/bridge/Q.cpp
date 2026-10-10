#include "pch.h"
#include "Q.h"
#include "QtXaml.h"

using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Interop;
using namespace WhatsApp::QtXaml;

DependencyProperty ^Q::s_contextProperty = nullptr;

DependencyProperty ^Q::ContextProperty::get()
{
    if (!s_contextProperty) {
        s_contextProperty = DependencyProperty::RegisterAttached(
            L"Context", TypeName(String::typeid), TypeName(Q::typeid),
            ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&Q::OnContextChanged)));
    }
    return s_contextProperty;
}

String ^Q::GetContext(DependencyObject ^target)
{
    return safe_cast<String ^>(target->GetValue(ContextProperty));
}

void Q::SetContext(DependencyObject ^target, String ^value)
{
    target->SetValue(ContextProperty, value);
}

void Q::OnContextChanged(DependencyObject ^target, DependencyPropertyChangedEventArgs ^e)
{
    if (Windows::ApplicationModel::DesignMode::DesignModeEnabled)
        return;
    FrameworkElement ^element = dynamic_cast<FrameworkElement ^>(target);
    if (!element)
        return;
    qx::initialize();
    element->DataContext = qx::wrap(qx::resolve(qx::str(safe_cast<String ^>(e->NewValue))));
}
