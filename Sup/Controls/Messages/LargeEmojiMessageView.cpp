//
// LargeEmojiMessageView.cpp
//

#include "pch.h"
#include "Controls\Messages\LargeEmojiMessageView.h"
#include "Controls\Messages\RichParagraph.h"

using namespace Sup::Controls;
using namespace Sup::ViewModels;

using namespace Windows::UI::Xaml::Controls;

LargeEmojiMessageView::LargeEmojiMessageView()
	: _footer(0, 0)
{
	DefaultStyleKey = L"Sup.Controls.LargeEmojiMessageView";
}

void LargeEmojiMessageView::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_text = dynamic_cast<RichTextBlock^>(GetTemplateChild(L"PART_Text"));
	Fill();
}

void LargeEmojiMessageView::Show(MessageItem^ item, Windows::Foundation::Size footer)
{
	_item = item;
	_footer = footer;
	Fill();
}

void LargeEmojiMessageView::Fill()
{
	if (_item == nullptr || _text == nullptr)
	{
		return;
	}
	_text->Blocks->Clear();
	_text->Blocks->Append(RichParagraph(_item->Rich(), _footer, _text->FontSize));
}
