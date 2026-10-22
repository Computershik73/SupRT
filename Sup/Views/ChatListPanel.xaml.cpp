//
// ChatListPanel.xaml.cpp
//

#include "pch.h"
#include "Views\ChatListPanel.xaml.h"
#include "Services\AppHost.h"

using namespace Sup::Views;
using namespace Sup::Services;

using namespace Platform;
using namespace Windows::UI::Xaml;

ChatListPanel::ChatListPanel()
	: _subscription(0), _languageSubscription(0)
{
	InitializeComponent();
	List->ItemsSource = AppHost::Current().Chats().Items();
	WeakReference weak(this);
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		ChatListPanel^ self = weak.Resolve<ChatListPanel>();
		if (self == nullptr || self->_subscription != 0)
		{
			return;
		}
		self->_subscription = AppHost::Current().Chats().Subscribe([weak]()
		{
			if (ChatListPanel^ panel = weak.Resolve<ChatListPanel>())
			{
				panel->ShowEmpty();
			}
		});
		self->_languageSubscription = AppHost::Current().Localizer().Subscribe([weak]()
		{
			if (ChatListPanel^ panel = weak.Resolve<ChatListPanel>())
			{
				panel->ShowEmpty();
			}
		});
		self->ShowEmpty();
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (ChatListPanel^ self = weak.Resolve<ChatListPanel>())
		{
			AppHost::Current().Chats().Unsubscribe(self->_subscription);
			AppHost::Current().Localizer().Unsubscribe(self->_languageSubscription);
			self->_subscription = self->_languageSubscription = 0;
		}
	});
}

void ChatListPanel::ShowEmpty()
{
	ViewModels::ChatListModel &chats = AppHost::Current().Chats();
	const bool empty = chats.IsLoaded() && chats.Items()->Size == 0;
	Empty->Visibility = empty ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	if (empty)
	{
		// ContactsPage.UpdateChatListHelpText: string.Format(StartNewChatHelpText, "➕").
		std::wstring text = AppHost::Current().Localizer().Get(L"StartNewChatHelpText")->Data();
		const size_t at = text.find(L"{0}");
		if (at != std::wstring::npos)
		{
			text.replace(at, 3, L"\x2795");
		}
		EmptyText->Text = ref new String(text.c_str());
	}
}
