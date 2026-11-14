//
// UnsupportedMessageView.cpp
//

#include "pch.h"
#include "Controls\Messages\UnsupportedMessageView.h"
#include "Controls\Messages\MessageMedia.h"
#include "Controls\Messages\RichParagraph.h"
#include "Services\AppHost.h"

using namespace Sup::Controls;
using namespace Sup::ViewModels;

using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

UnsupportedMessageView::UnsupportedMessageView()
	: _footer(0, 0), _underAuthor(false)
{
	DefaultStyleKey = L"Sup.Controls.UnsupportedMessageView";
}

void UnsupportedMessageView::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_text = dynamic_cast<RichTextBlock^>(GetTemplateChild(L"PART_Text"));
	Fill();
}

void UnsupportedMessageView::Show(MessageItem^ item, Windows::Foundation::Size footer, bool underAuthor)
{
	_item = item;
	_footer = footer;
	_underAuthor = underAuthor;
	Fill();
}

void UnsupportedMessageView::Fill()
{
	if (_item == nullptr || _text == nullptr)
	{
		return;
	}
	_text->Margin = Thickness(0, _underAuthor ? -1.6 : 3.2, 0, 0);
	Platform::String^ words = Sup::Services::AppHost::Current().Localizer().Get(L"UnsupportedMessage");
	sup::data::RichText text;
	text.text.assign(words->Data(), words->Length());
	sup::data::RichSpan all = { 0, text.text.size(), 0, std::wstring() };
	text.spans.push_back(all);
	_text->Foreground = SideText(_item);
	_text->Blocks->Clear();
	_text->Blocks->Append(RichParagraph(text, _footer, _text->FontSize));
}
