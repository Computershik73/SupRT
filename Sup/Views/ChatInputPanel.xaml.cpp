//
// ChatInputPanel.xaml.cpp
//

#include "pch.h"
#include "Views\ChatInputPanel.xaml.h"

using namespace Sup::Views;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::UI::Xaml;

ChatInputPanel::ChatInputPanel()
	: _attach(false)
{
	InitializeComponent();
	WeakReference weak(this);
	Box->TextChanged = [weak]()
	{
		ChatInputPanel^ self = weak.Resolve<ChatInputPanel>();
		if (self != nullptr && self->TextChanged)
		{
			self->TextChanged();
		}
	};
}

void ChatInputPanel::SetReply(MessageItem^ item, String^ author)
{
	_reply = item;
	ReplyPanel->Visibility = item != nullptr ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	if (item == nullptr)
	{
		return;
	}
	ReplyAuthor->Text = author;
	ReplyText->Text = item->Text;
}

void ChatInputPanel::ShowAttach(double height)
{
	_attach = height > 0;
	AttachHost->Height = height;
	AttachHost->Visibility = _attach ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
}

void ChatInputPanel::OnDismissReply(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	SetReply(nullptr, nullptr);
}
