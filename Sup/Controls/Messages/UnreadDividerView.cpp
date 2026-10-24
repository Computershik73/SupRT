//
// UnreadDividerView.cpp
//

#include "pch.h"
#include "Controls\Messages\UnreadDividerView.h"

using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::UI::Xaml::Controls;

UnreadDividerView::UnreadDividerView()
	: _shown(L"")
{
	DefaultStyleKey = L"Sup.Controls.UnreadDividerView";
}

void UnreadDividerView::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_text = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Text"));
	if (_text != nullptr)
	{
		_text->Text = _shown;
	}
}

void UnreadDividerView::Show(String^ text)
{
	_shown = text;
	if (_text != nullptr)
	{
		_text->Text = text;
	}
}
