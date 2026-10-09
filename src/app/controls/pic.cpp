#include "pch.h"
#include "controls/pic.h"

#include "media/imageloader.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Interop;
using namespace Windows::UI::Xaml::Media;

DependencyProperty ^Pic::s_pathProperty = nullptr;
DependencyProperty ^Pic::s_sideProperty = nullptr;

DependencyProperty ^Pic::PathProperty::get()
{
    if (!s_pathProperty) {
        s_pathProperty = DependencyProperty::RegisterAttached(
            L"Path", TypeName(String::typeid), TypeName(Pic::typeid),
            ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&Pic::OnPathChanged)));
    }
    return s_pathProperty;
}

DependencyProperty ^Pic::SideProperty::get()
{
    if (!s_sideProperty) {
        s_sideProperty = DependencyProperty::RegisterAttached(
            L"Side", TypeName(int::typeid), TypeName(Pic::typeid),
            ref new PropertyMetadata(Windows::Foundation::PropertyValue::CreateInt32(0)));
    }
    return s_sideProperty;
}

String ^Pic::GetPath(DependencyObject ^target)
{
    return safe_cast<String ^>(target->GetValue(PathProperty));
}

void Pic::SetPath(DependencyObject ^target, String ^value)
{
    target->SetValue(PathProperty, value);
}

int Pic::GetSide(DependencyObject ^target)
{
    IBox<int> ^box = dynamic_cast<IBox<int> ^>(target->GetValue(SideProperty));
    return box != nullptr ? box->Value : 0;
}

void Pic::SetSide(DependencyObject ^target, int value)
{
    target->SetValue(SideProperty, value);
}

void Pic::OnPathChanged(DependencyObject ^target, DependencyPropertyChangedEventArgs ^e)
{
    if (Windows::ApplicationModel::DesignMode::DesignModeEnabled)
        return;
    Image ^image = dynamic_cast<Image ^>(target);
    if (image == nullptr)
        return;
    String ^path = dynamic_cast<String ^>(e->NewValue);
    image->Source = nullptr;
    if (path == nullptr || path->IsEmpty())
        return;
    WeakReference weak(image);
    ImageLoader::load(path, GetSide(image), [weak, path](ImageSource ^source) {
        Image ^img = weak.Resolve<Image>();
        if (img == nullptr || source == nullptr)
            return;
        String ^now = GetPath(img);
        if (now != nullptr && String::CompareOrdinal(now, path) == 0)
            img->Source = source;
    });
}
