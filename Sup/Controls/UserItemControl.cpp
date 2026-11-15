//
// UserItemControl.cpp
//

#include "pch.h"
#include "Controls\UserItemControl.h"
#include "Data\utf.h"
#include "Services\AppHost.h"

#include <cmath>

using namespace Sup::Controls;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

DependencyProperty^ UserItemControl::s_itemProperty = nullptr;

void UserItemControl::Register()
{
	if (s_itemProperty != nullptr)
	{
		return;
	}
	s_itemProperty = DependencyProperty::Register(L"Item", Object::typeid, UserItemControl::typeid,
		ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&UserItemControl::OnItemChanged)));
}

UserItemControl::UserItemControl()
{
	DefaultStyleKey = L"Sup.Controls.UserItemControl";
}

Object^ UserItemControl::Item::get()
{
	return GetValue(s_itemProperty);
}

void UserItemControl::Item::set(Object^ value)
{
	SetValue(s_itemProperty, value);
}

void UserItemControl::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_name = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Name"));
	_upperRight = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_UpperRight"));
	_lowerRight = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_LowerRight"));
	_picture = dynamic_cast<Image^>(GetTemplateChild(L"PART_Picture"));
	_shownUri = nullptr;
	Show();
}

void UserItemControl::OnItemChanged(DependencyObject^ target, DependencyPropertyChangedEventArgs^ e)
{
	(void) e;
	safe_cast<UserItemControl^>(target)->Show();
}

void UserItemControl::Show()
{
	ContactItem^ item = dynamic_cast<ContactItem^>(Item);
	if (_name == nullptr)
	{
		return;  // no template yet: OnApplyTemplate shows it
	}
	_name->Text = item != nullptr ? item->Name : L"";
	String^ upper = item != nullptr ? item->UpperRight : L"";
	String^ lower = item != nullptr ? item->LowerRight : L"";
	if (_upperRight != nullptr)
	{
		_upperRight->Text = upper;
		_upperRight->Visibility = upper->IsEmpty() ? Windows::UI::Xaml::Visibility::Collapsed : Windows::UI::Xaml::Visibility::Visible;
	}
	if (_lowerRight != nullptr)
	{
		_lowerRight->Text = lower;
		_lowerRight->Visibility = lower->IsEmpty() ? Windows::UI::Xaml::Visibility::Collapsed : Windows::UI::Xaml::Visibility::Visible;
	}
	if (_picture == nullptr)
	{
		return;
	}
	if (item != nullptr && !item->AvatarKnown)
	{
		Sup::Services::AppHost::Current().Chats().RequestAvatar(sup::data::utf8(item->Jid->Data(), item->Jid->Length()));
	}
	String^ uri = item != nullptr ? item->AvatarUri : L"";
	if (_shownUri != nullptr && uri == _shownUri)
	{
		return;
	}
	_shownUri = uri;
	if (uri->IsEmpty())
	{
		_picture->Source = nullptr;  // the default under it
		return;
	}
	// 54.4 DIP in the screen's pixels, as the chat rows decode theirs.
	const double scale = Windows::Graphics::Display::DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel;
	auto bitmap = ref new Windows::UI::Xaml::Media::Imaging::BitmapImage();
	bitmap->DecodePixelWidth = static_cast<int>(std::ceil(54.4 * scale));
	bitmap->UriSource = ref new Windows::Foundation::Uri(uri);
	_picture->Source = bitmap;
}
