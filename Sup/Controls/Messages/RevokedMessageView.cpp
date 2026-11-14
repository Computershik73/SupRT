//
// RevokedMessageView.cpp
//

#include "pch.h"
#include "Controls\Messages\RevokedMessageView.h"
#include "Controls\Messages\MessageMedia.h"
#include "Controls\Messages\RichParagraph.h"

using namespace Sup::Controls;
using namespace Sup::ViewModels;

using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

RevokedMessageView::RevokedMessageView()
	: _footer(0, 0), _underAuthor(false)
{
	DefaultStyleKey = L"Sup.Controls.RevokedMessageView";
}

void RevokedMessageView::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_icon = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Icon"));
	_text = dynamic_cast<RichTextBlock^>(GetTemplateChild(L"PART_Text"));
	Fill();
}

void RevokedMessageView::Show(MessageItem^ item, Windows::Foundation::Size footer, bool underAuthor)
{
	_item = item;
	_footer = footer;
	_underAuthor = underAuthor;
	Fill();
}

void RevokedMessageView::Fill()
{
	if (_item == nullptr || _text == nullptr)
	{
		return;
	}
	// The text's top: 4 x 0.8, -2 x 0.8 under an author (as a text's).
	const double top = _underAuthor ? -1.6 : 3.2;
	_text->Margin = Thickness(9.6, top, 0, 0);
	_icon->Margin = Thickness(0, top + 3.2, 0, 0);
	_text->Foreground = SideText(_item);
	_text->Blocks->Clear();
	_text->Blocks->Append(RichParagraph(_item->Rich(), _footer, _text->FontSize));
}
