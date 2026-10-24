//
// UserItemControl.cpp
//

#include "pch.h"
#include "Controls\UserItemControl.h"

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
}
