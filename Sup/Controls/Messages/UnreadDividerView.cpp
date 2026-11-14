//
// UnreadDividerView.cpp
//

#include "pch.h"
#include "Controls\Messages\UnreadDividerView.h"

using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::UI::Xaml::Controls;

UnreadDividerView::UnreadDividerView()
	: _shown(L""), _icon(nullptr)
{
	DefaultStyleKey = L"Sup.Controls.UnreadDividerView";
}

void UnreadDividerView::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_text = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Text"));
	_iconPart = dynamic_cast<Windows::UI::Xaml::Controls::BitmapIcon^>(GetTemplateChild(L"PART_Arrow"));
	Show(_shown, _icon);
}

void UnreadDividerView::Show(String^ text, String^ icon)
{
	_shown = text;
	_icon = icon;
	if (_text != nullptr)
	{
		_text->Text = text;
	}
	if (_iconPart != nullptr)
	{
		_iconPart->Visibility = icon != nullptr ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
		if (icon != nullptr)
		{
			_iconPart->UriSource = ref new Windows::Foundation::Uri(icon);
		}
	}
}
