//
// TextMessageView.cpp
//

#include "pch.h"
#include "Controls\Messages\TextMessageView.h"
#include "Controls\Messages\MessageMedia.h"
#include "Controls\Messages\RichParagraph.h"

using namespace Sup::Controls;
using namespace Sup::ViewModels;

using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

TextMessageView::TextMessageView()
	: _footer(0, 0), _underAuthor(false)
{
	DefaultStyleKey = L"Sup.Controls.TextMessageView";
}

void TextMessageView::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_text = dynamic_cast<RichTextBlock^>(GetTemplateChild(L"PART_Text"));
	Fill();
}

void TextMessageView::Show(MessageItem^ item, Windows::Foundation::Size footer, bool underAuthor)
{
	_item = item;
	_footer = footer;
	_underAuthor = underAuthor;
	Fill();
}

void TextMessageView::Fill()
{
	if (_item == nullptr || _text == nullptr)
	{
		return;
	}
	// The glyphs' middle on the bubble's: a line's box has more room over the
	// letters than under them, so the text stands 3.2 up from the padding's middle.
	_text->Margin = Thickness(0, -1.6, 0, 3.2);
	_text->Foreground = SideText(_item);
	_text->Blocks->Clear();
	_text->Blocks->Append(RichParagraph(_item->Rich(), _footer, _text->FontSize));
}
