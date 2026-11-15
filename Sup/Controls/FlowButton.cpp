//
// FlowButton.cpp
//

#include "pch.h"
#include "Controls\FlowButton.h"

using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

DependencyProperty^ FlowButton::s_iconProperty = nullptr;
DependencyProperty^ FlowButton::s_iconSideProperty = nullptr;

namespace
{
	const double kEdge = 19;  // from the text, and from the circle, to its edge of the screen
	const double kPicture = 54.4;  // a list row's picture (UserItemControl): LeftWithText stands in such a list
}

void FlowButton::Register()
{
	if (s_iconProperty != nullptr)
	{
		return;
	}
	s_iconProperty = DependencyProperty::Register(L"Icon", IconElement::typeid, FlowButton::typeid,
		ref new PropertyMetadata(nullptr));
	s_iconSideProperty = DependencyProperty::Register(L"IconSide", FlowIconSide::typeid, FlowButton::typeid,
		ref new PropertyMetadata(FlowIconSide::Right, ref new PropertyChangedCallback(&FlowButton::OnIconSideChanged)));
}

FlowButton::FlowButton()
{
	DefaultStyleKey = L"Sup.Controls.FlowButton";
}

IconElement^ FlowButton::Icon::get()
{
	return safe_cast<IconElement^>(GetValue(s_iconProperty));
}

void FlowButton::Icon::set(IconElement^ value)
{
	SetValue(s_iconProperty, value);
}

FlowIconSide FlowButton::IconSide::get()
{
	return safe_cast<FlowIconSide>(GetValue(s_iconSideProperty));
}

void FlowButton::IconSide::set(FlowIconSide value)
{
	SetValue(s_iconSideProperty, value);
}

void FlowButton::OnApplyTemplate()
{
	Button::OnApplyTemplate();
	_text = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Text"));
	_icon = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Icon"));
	ApplySide();
}

void FlowButton::OnIconSideChanged(DependencyObject^ target, DependencyPropertyChangedEventArgs^ e)
{
	(void) e;
	safe_cast<FlowButton^>(target)->ApplySide();
}

void FlowButton::ApplySide()
{
	if (_text == nullptr || _icon == nullptr)
	{
		return;
	}
	const bool right = IconSide == FlowIconSide::Right;
	const bool beside = IconSide == FlowIconSide::LeftWithText;
	_text->HorizontalAlignment = right || beside ? Windows::UI::Xaml::HorizontalAlignment::Left
		: Windows::UI::Xaml::HorizontalAlignment::Right;
	_text->Margin = right ? Thickness(kEdge, 0, 0, 0) : beside ? Thickness(kEdge + kPicture + 14.4, 0, 0, 0)
		: Thickness(0, 0, kEdge, 0);
	_icon->HorizontalAlignment = right ? Windows::UI::Xaml::HorizontalAlignment::Right : Windows::UI::Xaml::HorizontalAlignment::Left;
	_icon->Margin = right ? Thickness(0, 0, kEdge, 0)
		: Thickness(kEdge + (beside ? (kPicture - _icon->Width) / 2 : 0), 0, 0, 0);
}
