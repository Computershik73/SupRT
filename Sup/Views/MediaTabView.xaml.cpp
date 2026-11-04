//
// MediaTabView.xaml.cpp
//

#include "pch.h"
#include "Views\MediaTabView.xaml.h"
#include "Controls\MediaCell.h"
#include "Data\utf.h"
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
	// Any page's cells: the core's preview, once per item (its model hears ThumbData).
	Sup::Controls::MediaCell::ThumbWanted = [](MediaItem^ item)
	{
		ControlClient &client = AppHost::Current().Client();
		if (!item->ThumbAsked() && client.IsReady())
		{
			item->MarkThumbAsked();
			client.Thumbnail(item->Id());
		}
	};
}

void MediaTabView::Open(String^ jid)
{
	Close();
	AppHost &host = AppHost::Current();
	_model.reset(new MediaModel(host.Client(), host.Reader(), host.Format(), host.Localizer()));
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

void MediaTabView::ShowState()
{
	const bool loaded = _model && _model->Loaded();
	const bool empty = loaded && _model->Items()->Size == 0;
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
		// No player of Sup's own (as the chat's bubbles): the phone's, once it is here.
		if (item->Downloaded() || item->Row().fromMe)
		{
			MediaActions::Open(item->Row());
		}
		else
		{
			_model->Download(item);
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
