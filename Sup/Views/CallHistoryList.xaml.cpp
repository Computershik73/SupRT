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

DataTemplate^ CallRowTemplateSelector::SelectTemplateCore(Object^ item)
{
	return dynamic_cast<ViewModels::CallGroupPanel^>(item) != nullptr ? Panel : Group;
}

DataTemplate^ CallRowTemplateSelector::SelectTemplateCore(Object^ item, DependencyObject^ container)
{
	(void) container;
	return SelectTemplateCore(item);
}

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
	auto group = dynamic_cast<ViewModels::CallLogItem^>(e->ClickedItem);
	if (group == nullptr)
	{
		return;
	}
	// The panel open now goes, another group's comes under its row: inserted
	// and removed items, which the list's own AddDeleteThemeTransition shows.
	ViewModels::CallLogModel &log = AppHost::Current().CallLog();
	ViewModels::CallGroupPanel^ old = log.OpenPanel();
	if (!log.IsOpen(group))
	{
		log.Open(group);
	}
	log.Remove(old);
}

void CallHistoryList::OnPanelPressed(Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e)
{
	(void) sender;
	e->Handled = true;  // the container's tilt stays with the rows
}

void CallHistoryList::OnWrite(Object^ sender, RoutedEventArgs^ e)
{
	(void) e;
	if (String^ jid = dynamic_cast<String^>(safe_cast<FrameworkElement^>(sender)->Tag))
	{
		Sup::Pages::ChatPage::Open(jid);
	}
}

void CallHistoryList::OnVideo(Object^ sender, RoutedEventArgs^ e)
{
	(void) e;
	AppHost &host = AppHost::Current();
	String^ jid = dynamic_cast<String^>(safe_cast<FrameworkElement^>(sender)->Tag);
	if (jid != nullptr && host.CallsAvailable())
	{
		host.Calls().Place(sup::data::utf8(jid->Data(), jid->Length()), true);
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
