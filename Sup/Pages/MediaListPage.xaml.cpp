//
// MediaListPage.xaml.cpp
//

#include "pch.h"
#include "Pages\MediaListPage.xaml.h"
#include "Pages\ChatMediaPage.xaml.h"
#include "Pages\ChatPage.xaml.h"
#include "Data\chattime.h"
#include "Services\AppHost.h"
#include "ViewModels\TabHeader.h"
#include "Controls\Overlay.h"
#include "Controls\MainPageTitlePanel.h"

using namespace Sup::Pages;
using namespace Sup::Services;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Navigation;

MediaListPage::MediaListPage()
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	ChatName->SetNamed(false);  // the main page's line itself, as the wizard's "SUP"
	ChatName->SetRinged(false);
}

void MediaListPage::Show(String^ jid, String^ name)
{
	auto frame = dynamic_cast<Windows::UI::Xaml::Controls::Frame^>(Window::Current->Content);
	if (frame != nullptr)
	{
		frame->Navigate(MediaListPage::typeid, jid + L"|" + (name != nullptr ? name : L""));
	}
}

void MediaListPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	Page::OnNavigatedTo(e);
	String^ parameter = dynamic_cast<String^>(e->Parameter);
	std::wstring p = parameter != nullptr ? parameter->Data() : L"";
	const size_t bar = p.find(L'|');
	String^ jid = ref new String(p.substr(0, bar).c_str());
	ChatName->Status = bar != std::wstring::npos ? ref new String(p.substr(bar + 1).c_str()) : L"";
	Localizer &loc = AppHost::Current().Localizer();
	VisualItem->Header = ref new TabHeader(loc.GetLower(L"Media"), 0);
	SoundItem->Header = ref new TabHeader(loc.GetLower(L"Audio"), 0);
	WeakReference weak(this);
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		if (Sup::Controls::Overlay::Any())
		{
			return;  // a layer is up (Controls/Overlay): its Back
		}
		MediaListPage^ self = weak.Resolve<MediaListPage>();
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			if (self->Days->IsShown())
			{
				self->Days->Hide();
			}
			else
			{
				self->Frame->GoBack();
			}
		}
	});
	Days->Picked = [weak](int64_t id)
	{
		MediaListPage^ self = weak.Resolve<MediaListPage>();
		if (self != nullptr && self->_picking != nullptr)
		{
			self->_picking->ScrollTo(id);
		}
	};
	Views::MediaTabView^ views[] = { Visual, Sound };
	const int kinds[] = { MediaModel::Visual, MediaModel::Sound };
	for (int i = 0; i < 2; ++i)
	{
		Views::MediaTabView^ view = views[i];
		view->Opened = [jid](MediaItem^ item)
		{
			ChatMediaPage::Show(jid, item->Id());
		};
		view->AudioOpened = [jid](MediaItem^ item)
		{
			ChatPage::ShowMessage(jid, item->Id());
		};
		WeakReference weakView(view);
		view->MonthTapped = [weak, weakView](int64_t ts)
		{
			MediaListPage^ self = weak.Resolve<MediaListPage>();
			Views::MediaTabView^ v = weakView.Resolve<Views::MediaTabView>();
			if (self != nullptr && v != nullptr)
			{
				self->ShowDays(v, ts);
			}
		};
		view->Open(jid, kinds[i]);
	}
}

void MediaListPage::OnNameSized(Object^ sender, SizeChangedEventArgs^ e)
{
	(void) sender;
	// The line's room is the pivot's, as the main page's (MetroMainView's Title).
	Tabs->Margin = Thickness(0, e->NewSize.Height, 0, 0);
}

void MediaListPage::ShowDays(Sup::Views::MediaTabView^ view, int64_t tsMs)
{
	if (Days->IsShown())
	{
		return;
	}
	const int64_t offset = Format::UtcOffsetMs();
	const std::vector<sup::data::MessageDay> days = view->Days(offset);
	if (days.empty())
	{
		return;
	}
	_picking = view;
	// Every day here is in the grid already: all of them can be opened.
	Days->Show(days, std::vector<bool>(days.size(), true), sup::data::localDay(tsMs, offset));
}

void MediaListPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	Page::OnNavigatedFrom(e);
	HardwareButtons::BackPressed -= _backToken;
	Days->Hide();
	Visual->Close();
	Sound->Close();
}
