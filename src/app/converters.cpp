#include "pch.h"
#include "converters.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Interop;

namespace
{
    bool asBool(Object ^value)
    {
        IBox<bool> ^box = dynamic_cast<IBox<bool> ^>(value);
        return box != nullptr && box->Value;
    }

    bool nonEmpty(Object ^value)
    {
        String ^text = dynamic_cast<String ^>(value);
        return text != nullptr && !text->IsEmpty();
    }

    Object ^visibility(bool on, Object ^parameter)
    {
        if (parameter != nullptr)
            on = !on;
        return on ? Visibility::Visible : Visibility::Collapsed;
    }

    Object ^resource(String ^key)
    {
        try {
            return Application::Current->Resources->Lookup(key);
        } catch (Exception ^) {
            return nullptr;
        }
    }
}

Object ^BoolToVisibility::Convert(Object ^value, TypeName, Object ^parameter, String ^)
{
    return visibility(asBool(value), parameter);
}

Object ^BoolToVisibility::ConvertBack(Object ^value, TypeName, Object ^, String ^)
{
    IBox<Visibility> ^box = dynamic_cast<IBox<Visibility> ^>(value);
    return box != nullptr && box->Value == Visibility::Visible;
}

Object ^StringToVisibility::Convert(Object ^value, TypeName, Object ^parameter, String ^)
{
    return visibility(nonEmpty(value), parameter);
}

Object ^StringToVisibility::ConvertBack(Object ^, TypeName, Object ^, String ^)
{
    throw ref new NotImplementedException();
}

Object ^Not::Convert(Object ^value, TypeName, Object ^, String ^)
{
    return !asBool(value);
}

Object ^Not::ConvertBack(Object ^value, TypeName, Object ^, String ^)
{
    return !asBool(value);
}

Object ^AccentWhenTrue::Convert(Object ^value, TypeName, Object ^, String ^)
{
    return resource(asBool(value) ? L"PhoneAccentBrush" : L"PhoneForegroundBrush");
}

Object ^AccentWhenTrue::ConvertBack(Object ^, TypeName, Object ^, String ^)
{
    throw ref new NotImplementedException();
}
