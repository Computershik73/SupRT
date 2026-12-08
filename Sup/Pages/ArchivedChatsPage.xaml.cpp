//
// ArchivedChatsPage.xaml.cpp
//

#include "pch.h"
#include "Pages\ArchivedChatsPage.xaml.h"
#include "Pages\ChatPage.xaml.h"
#include "Services\AppHost.h"
#include "Views\ChatListPanel.xaml.h"
#include "Controls\Overlay.h"

using namespace Sup::Pages;
using namespace Sup::Services;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Navigation;

ArchivedChatsPage::ArchivedChatsPage()
	: _subscription(0)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	PageTitle->LargeTitle = AppHost::Current().Localizer().GetLower(L"ArchivedChats");
	List->ItemsSource = AppHost::Current().Chats().Archived();
}

void ArchivedChatsPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	Page::OnNavigatedTo(e);
	WeakReference weak(this);
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		if (Sup::Controls::Overlay::Any())
		{
			return;  // a layer is up (Controls/Overlay): its Back
		}
		ArchivedChatsPage^ self = weak.Resolve<ArchivedChatsPage>();
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			self->Frame->GoBack();
		}
	});
	_subscription = AppHost::Current().Chats().Subscribe([weak]()
	{
		if (ArchivedChatsPage^ self = weak.Resolve<ArchivedChatsPage>())
		{
			self->ShowEmpty();
		}
	});
	ShowEmpty();
}

void ArchivedChatsPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	Page::OnNavigatedFrom(e);
	HardwareButtons::BackPressed -= _backToken;
	AppHost::Current().Chats().Unsubscribe(_subscription);
	_subscription = 0;
}

void ArchivedChatsPage::ShowEmpty()
{
	AppHost &host = AppHost::Current();
	const bool empty = host.Chats().IsLoaded() && host.Chats().Archived()->Size == 0;
	Empty->Text = host.Localizer().Get(L"SupArchiveEmpty");
	Empty->Visibility = empty ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
}

void ArchivedChatsPage::OnRowClick(Object^ sender, ItemClickEventArgs^ e)
{
	if (auto chat = dynamic_cast<ViewModels::ChatItem^>(e->ClickedItem))
	{
		ChatPage::Open(chat->Jid, Sup::Views::ChatListPanel::NameIn(dynamic_cast<ListViewBase^>(sender), chat));
	}
}

void ArchivedChatsPage::OnRowHolding(Object^ sender, Windows::UI::Xaml::Input::HoldingRoutedEventArgs^ e)
{
	if (e->HoldingState != Windows::UI::Input::HoldingState::Started)
	{
		return;
	}
	auto row = safe_cast<FrameworkElement^>(sender);
	if (auto chat = dynamic_cast<ViewModels::ChatItem^>(row->DataContext))
	{
		Sup::Views::ChatListPanel::ShowChatMenu(chat, row);
		e->Handled = true;
	}
}
