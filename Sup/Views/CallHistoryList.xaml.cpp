//
// CallHistoryList.xaml.cpp
//

#include "pch.h"
#include "Views\CallHistoryList.xaml.h"
#include "Data\utf.h"
#include "Pages\ChatPage.xaml.h"
#include "Services\AppHost.h"

using namespace Sup::Views;
using namespace Sup::Services;

using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

CallHistoryList::CallHistoryList()
	: _subscription(0)
{
	InitializeComponent();
	List->ItemsSource = AppHost::Current().CallLog().Items();
	WeakReference weak(this);
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		CallHistoryList^ self = weak.Resolve<CallHistoryList>();
		if (self == nullptr || self->_subscription != 0)
		{
			return;
		}
		self->_subscription = AppHost::Current().CallLog().Subscribe([weak]()
		{
			if (CallHistoryList^ list = weak.Resolve<CallHistoryList>())
			{
				list->ShowEmpty();
			}
		});
		self->ShowEmpty();
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		CallHistoryList^ self = weak.Resolve<CallHistoryList>();
		if (self != nullptr && self->_subscription != 0)
		{
			AppHost::Current().CallLog().Unsubscribe(self->_subscription);
			self->_subscription = 0;
		}
	});
}

void CallHistoryList::ShowEmpty()
{
	AppHost &host = AppHost::Current();
	const bool empty = host.CallLog().IsLoaded() && host.CallLog().Items()->Size == 0;
	Empty->Text = host.Localizer().Get(L"CallHistoryEmptyTooltip");
	Empty->Visibility = empty ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
}

void CallHistoryList::OnItemClick(Object^ sender, ItemClickEventArgs^ e)
{
	(void) sender;
	if (ViewModels::CallLogItem^ item = dynamic_cast<ViewModels::CallLogItem^>(e->ClickedItem))
	{
		Sup::Pages::ChatPage::OpenFrom(item->Jid, nullptr, Windows::Foundation::Point(0, 0), nullptr);  // the chat list's fade, no name to fly
	}
}

void CallHistoryList::OnCall(Object^ sender, RoutedEventArgs^ e)
{
	(void) e;
	AppHost &host = AppHost::Current();
	String^ jid = dynamic_cast<String^>(safe_cast<FrameworkElement^>(sender)->Tag);
	if (jid != nullptr && host.CallsAvailable())
	{
		host.Calls().Place(sup::data::utf8(jid->Data(), jid->Length()));
	}
}
