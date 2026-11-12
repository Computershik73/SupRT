//
// UnreadDividerView.cpp
//

#include "pch.h"
#include "Controls\Messages\UnreadDividerView.h"

using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::UI::Xaml::Controls;

UnreadDividerView::UnreadDividerView()
	: _shown(L""), _arrow(true)
{
	DefaultStyleKey = L"Sup.Controls.UnreadDividerView";
}

void UnreadDividerView::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_text = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Text"));
	_arrowPart = dynamic_cast<Windows::UI::Xaml::UIElement^>(GetTemplateChild(L"PART_Arrow"));
	Show(_shown, _arrow);
}

void UnreadDividerView::Show(String^ text, bool arrow)
{
	_shown = text;
	_arrow = arrow;
	if (_text != nullptr)
	{
		_text->Text = text;
	}
	if (_arrowPart != nullptr)
	{
		_arrowPart->Visibility = arrow ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	}
}
