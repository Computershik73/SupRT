//
// QuotedMessageView.cpp
//

#include "pch.h"
#include "Controls\Messages\QuotedMessageView.h"
#include "Controls\MessageBubble.h"
#include "Controls\Messages\MessageMedia.h"

using namespace Sup::Controls;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Input;

QuotedMessageView::QuotedMessageView()
{
	DefaultStyleKey = L"Sup.Controls.QuotedMessageView";
}

void QuotedMessageView::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_root = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Root"));
	_author = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Author"));
	_text = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Text"));
	_bar = dynamic_cast<Windows::UI::Xaml::Shapes::Rectangle^>(GetTemplateChild(L"PART_Bar"));
	SwipeWithBubble(safe_cast<UIElement^>(GetTemplateChild(L"PART_Tap")));
	safe_cast<Windows::UI::Xaml::Controls::Primitives::ButtonBase^>(GetTemplateChild(L"PART_Tap"))->Click +=
		ref new RoutedEventHandler(this, &QuotedMessageView::OnClick);
	Fill();
}

void QuotedMessageView::Show(MessageItem^ item)
{
	_item = item;
	Fill();
}

void QuotedMessageView::Fill()
{
	if (_item == nullptr || _root == nullptr)
	{
		return;
	}
	Windows::UI::Xaml::Media::Brush^ side = SideText(_item);
	_author->Foreground = side;
	_text->Foreground = side;
	_bar->Fill = side;
	_author->Text = _item->QuoteAuthor;
	_text->Text = _item->QuoteText;
	_text->Visibility = _item->QuoteText->IsEmpty() ? Windows::UI::Xaml::Visibility::Collapsed
		: Windows::UI::Xaml::Visibility::Visible;
}

void QuotedMessageView::OnClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	const int64_t quoted = _item != nullptr ? _item->Row().quotedId : 0;
	if (quoted != 0 && MessageBubble::QuoteTapped && !MessageBubble::JustSwiped())
	{
		MessageBubble::QuoteTapped(quoted);
	}
}
