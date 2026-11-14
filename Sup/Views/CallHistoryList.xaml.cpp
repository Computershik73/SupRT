//
// CallHistoryList.xaml.cpp
//

#include "pch.h"
#include "Views\CallHistoryList.xaml.h"
#include "Data\utf.h"
#include "Pages\ChatPage.xaml.h"
#include "Services\AppHost.h"
#include "Controls\Motion.h"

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
	: _subscription(0), _rolling(false)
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
	if (group == nullptr || _rolling)
	{
		return;
	}
	ViewModels::CallLogModel &log = AppHost::Current().CallLog();
	if (log.IsOpen(group))
	{
		// Rolled up first, taken out after: the rows follow it up.
		FrameworkElement^ panel = PanelElement(nullptr);
		if (panel == nullptr)
		{
			log.Close();
			return;
		}
		Roll(panel, false, []() { AppHost::Current().CallLog().Close(); });
		return;
	}
	ViewModels::CallGroupPanel^ panel = log.Open(group);
	List->UpdateLayout();  // the panel's container, to measure it
	if (FrameworkElement^ element = PanelElement(panel))
	{
		Roll(element, true, []() {});
	}
}

FrameworkElement^ CallHistoryList::PanelElement(Object^ panel)
{
	// nullptr: the open one, wherever it is.
	for (unsigned i = 0; panel == nullptr && i < List->Items->Size; ++i)
	{
		if (dynamic_cast<ViewModels::CallGroupPanel^>(List->Items->GetAt(i)) != nullptr)
		{
			panel = List->Items->GetAt(i);
		}
	}
	auto container = panel != nullptr ? dynamic_cast<ListViewItem^>(List->ContainerFromItem(panel)) : nullptr;
	auto element = container != nullptr ? dynamic_cast<FrameworkElement^>(container->ContentTemplateRoot) : nullptr;
	return element != nullptr && element->ActualHeight > 0 ? element : nullptr;
}

void CallHistoryList::Roll(FrameworkElement^ element, bool open, std::function<void()> done)
{
	auto scale = ref new Windows::UI::Xaml::Media::ScaleTransform();
	auto clip = ref new Windows::UI::Xaml::Media::RectangleGeometry();
	clip->Rect = Windows::Foundation::Rect(0, 0, static_cast<float>(element->ActualWidth), static_cast<float>(element->ActualHeight));
	clip->Transform = scale;
	element->Clip = clip;
	// The end value set before Begin, only Stop at the end: a value written
	// when a board ends does not show on the phone (probes D3, D4).
	scale->ScaleY = open ? 1 : 0;
	auto board = ref new Windows::UI::Xaml::Media::Animation::Storyboard();
	if (open)
	{
		Sup::Controls::Motion::AddSlide(board, scale, L"ScaleY", 0, 1, 0, 0.35);
	}
	else
	{
		Sup::Controls::Motion::AddSlideAway(board, scale, L"ScaleY", 1, 0, 0, 0.25);
	}
	_rolling = true;
	WeakReference weak(this);
	board->Completed += ref new Windows::Foundation::EventHandler<Object^>([weak, element, done](Object^ sender, Object^)
	{
		safe_cast<Windows::UI::Xaml::Media::Animation::Storyboard^>(sender)->Stop();
		if (CallHistoryList^ self = weak.Resolve<CallHistoryList>())
		{
			self->_rolling = false;
		}
		done();                 // rolled up: out before the clip goes, or it shows whole for a frame
		element->Clip = nullptr;
	});
	board->Begin();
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
		Sup::Pages::ChatPage::OpenFrom(jid, nullptr, Windows::Foundation::Point(0, 0), nullptr);  // the chat list's fade, no name to fly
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
