//
// MediaTabView.xaml.cpp
//

#include "pch.h"
#include "Views\MediaTabView.xaml.h"
#include "Controls\MediaCell.h"
#include "Data\utf.h"
#include "Data\chattime.h"
#include "Services\AppHost.h"
#include "Services\Forwarding.h"
#include "Services\MediaActions.h"

using namespace Sup::Views;
using namespace Sup::Services;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Data;
using namespace Windows::UI::Xaml::Input;

MediaTabView::MediaTabView()
	: _subscription(0)
{
	InitializeComponent();
	Cells->Holding += ref new HoldingEventHandler(this, &MediaTabView::OnHolding);
}

void MediaTabView::Open(String^ jid, int kinds)
{
	Close();
	AppHost &host = AppHost::Current();
	_model.reset(new MediaModel(host.Client(), host.Reader(), host.Format(), host.Localizer()));
	_model->SetKinds(kinds);
	_model->Open(sup::data::utf8(jid->Data(), jid->Length()), false);
	safe_cast<CollectionViewSource^>(Resources->Lookup(ref new String(L"Groups")))->Source = _model->Groups();
	WeakReference weak(this);
	_subscription = _model->Subscribe([weak]()
	{
		if (MediaTabView^ self = weak.Resolve<MediaTabView>())
		{
			self->ShowState();
		}
	});
	NoMedia->Text = host.Localizer().Get(L"NoMediaForThread");
	SendTip->Text = host.Localizer().Get(L"SendMediaTip");
	ShowState();
}

void MediaTabView::Close()
{
	if (_model)
	{
		_model->Unsubscribe(_subscription);
		_model->Close();
		safe_cast<CollectionViewSource^>(Resources->Lookup(ref new String(L"Groups")))->Source = nullptr;
		_model.reset();
	}
}

std::vector<sup::data::MessageDay> MediaTabView::Days(int64_t utcOffsetMs) const
{
	std::vector<sup::data::MessageDay> days;
	if (!_model)
	{
		return days;
	}
	// The rows are newest first: walked from the end, oldest first; a day's
	// newest is the last one seen of it.
	const std::vector<sup::data::MediaRow> &rows = _model->Rows();
	for (size_t i = rows.size(); i-- > 0;)
	{
		if (!_model->Shows(rows[i]))
		{
			continue;
		}
		const int64_t day = sup::data::localDay(rows[i].ts, utcOffsetMs);
		if (days.empty() || days.back().day != day)
		{
			sup::data::MessageDay d;
			d.day = day;
			days.push_back(d);
		}
		days.back().firstId = rows[i].id;
		++days.back().count;
	}
	return days;
}

void MediaTabView::ScrollTo(int64_t id)
{
	if (MediaItem^ item = _model ? _model->Find(id) : nullptr)
	{
		Cells->ScrollIntoView(item, ScrollIntoViewAlignment::Leading);
	}
}

void MediaTabView::OnHeadTapped(Object^ sender, TappedRoutedEventArgs^ e)
{
	e->Handled = true;
	auto head = dynamic_cast<FrameworkElement^>(sender);
	MediaGroupItem^ group = head != nullptr ? dynamic_cast<MediaGroupItem^>(head->DataContext) : nullptr;
	MediaItem^ first = group != nullptr && group->Items->Size > 0 ? dynamic_cast<MediaItem^>(group->Items->GetAt(0)) : nullptr;
	if (first != nullptr && MonthTapped)
	{
		MonthTapped(first->Row().ts);
	}
}

void MediaTabView::ShowState()
{
	const bool loaded = _model && _model->Loaded();
	const bool empty = loaded && _model->Groups()->Size == 0;  // none of this view's kinds
	Loading->Visibility = loaded ? Windows::UI::Xaml::Visibility::Collapsed : Windows::UI::Xaml::Visibility::Visible;
	Loading->IsIndeterminate = !loaded;
	Empty->Visibility = empty ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
}

void MediaTabView::OnItemClick(Object^ sender, ItemClickEventArgs^ e)
{
	(void) sender;
	MediaItem^ item = dynamic_cast<MediaItem^>(e->ClickedItem);
	if (item == nullptr || !_model)
	{
		return;
	}
	if (item->IsAudio)
	{
		// Played in its chat, as the bubbles play it (Services/VoicePlayer): the
		// phone's app knows no Opus and sent the user to the Store.
		if (AudioOpened)
		{
			AudioOpened(item);
		}
		return;
	}
	if (Opened)
	{
		Opened(item);
	}
}

void MediaTabView::OnHolding(Object^ sender, HoldingRoutedEventArgs^ e)
{
	(void) sender;
	if (e->HoldingState != Windows::UI::Input::HoldingState::Started)
	{
		return;
	}
	auto source = dynamic_cast<FrameworkElement^>(e->OriginalSource);
	MediaItem^ item = source != nullptr ? dynamic_cast<MediaItem^>(source->DataContext) : nullptr;
	if (item == nullptr)
	{
		return;
	}
	e->Handled = true;
	Localizer &loc = AppHost::Current().Localizer();
	auto menu = ref new MenuFlyout();
	auto forward = ref new MenuFlyoutItem();
	forward->Text = loc.Get(L"Forward");
	const sup::data::MediaRow row = item->Row();
	forward->Click += ref new RoutedEventHandler([row](Object^, RoutedEventArgs^)
	{
		Forwarding::Start(std::vector<sup::data::MessageRow>(1, Forwarding::RowOf(row)));
	});
	auto remove = ref new MenuFlyoutItem();
	remove->Text = loc.Get(L"Delete");
	remove->Click += ref new RoutedEventHandler([row](Object^, RoutedEventArgs^)
	{
		MediaActions::ConfirmDelete(row);
	});
	menu->Items->Append(forward);
	menu->Items->Append(remove);
	menu->ShowAt(source);
}
