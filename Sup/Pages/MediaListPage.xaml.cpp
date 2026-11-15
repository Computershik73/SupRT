//
// MediaListPage.xaml.cpp
//

#include "pch.h"
#include "Pages\MediaListPage.xaml.h"
#include "Pages\ChatMediaPage.xaml.h"
#include "Pages\ChatPage.xaml.h"
#include "Services\AppHost.h"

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
	PageTitle->SmallTitle = bar != std::wstring::npos ? ref new String(p.substr(bar + 1).c_str()) : L"";
	PageTitle->LargeTitle = AppHost::Current().Localizer().GetLower(L"Media");
	WeakReference weak(this);
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		MediaListPage^ self = weak.Resolve<MediaListPage>();
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			self->Frame->GoBack();
		}
	});
	MediaView->Opened = [jid](MediaItem^ item)
	{
		ChatMediaPage::Show(jid, item->Id());
	};
	MediaView->AudioOpened = [jid](MediaItem^ item)
	{
		ChatPage::ShowMessage(jid, item->Id());
	};
	MediaView->Open(jid);
}

void MediaListPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	Page::OnNavigatedFrom(e);
	HardwareButtons::BackPressed -= _backToken;
	MediaView->Close();
}
