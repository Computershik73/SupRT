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
	: _subscription(0)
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
		self->ShowEmpty();
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (ChatListPanel^ self = weak.Resolve<ChatListPanel>())
		{
			AppHost::Current().Chats().Unsubscribe(self->_subscription);
			self->_subscription = 0;
		}
	});
}

void ChatListPanel::ShowEmpty()
{
	ViewModels::ChatListModel &chats = AppHost::Current().Chats();
	Empty->Visibility = chats.IsLoaded() && chats.Items()->Size == 0 ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
}
