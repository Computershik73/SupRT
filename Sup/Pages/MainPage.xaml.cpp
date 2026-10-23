//
// MainPage.xaml.cpp
//

#include "pch.h"
#include "Pages\MainPage.xaml.h"
#include "Pages\SettingsPage.xaml.h"
#include "Services\AppHost.h"
#include "Views\MetroMainView.xaml.h"
#include "Views\ZuneMainView.xaml.h"

using namespace Sup::Pages;
using namespace Sup::Services;
using namespace Sup::Views;

using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Navigation;

MainPage::MainPage()
	: _style(-1)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Required;
	// The one app bar of the page (see the header): the XAML's, with Zune's
	// commands kept aside to come back after Metro's.
	_bar = safe_cast<Windows::UI::Xaml::Controls::CommandBar^>(BottomAppBar);
	for (auto command : _bar->PrimaryCommands)
	{
		_zunePrimary.push_back(command);
	}
}

void MainPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	ShowStyle();
	// A launch or the wizard's end: the view's intro; back from another page: none.
	if (e->NavigationMode == NavigationMode::New)
	{
		String^ from = dynamic_cast<String^>(e->Parameter);
		const bool fromSetup = from != nullptr && String::CompareOrdinal(from, L"setup") == 0;
		if (ZuneMainView^ zune = dynamic_cast<ZuneMainView^>(Host->Content))
		{
			zune->Intro(fromSetup);
		}
		else if (MetroMainView^ metro = dynamic_cast<MetroMainView^>(Host->Content))
		{
			// From the wizard the frame's turnstile brings it, the rows staggered.
			if (!fromSetup)
			{
				metro->Intro();
			}
		}
	}
}

void MainPage::ShowStyle()
{
	const int style = AppHost::Current().Settings().MainStyle();
	if (style == _style)
	{
		return;
	}
	_style = style;
	if (style == 1)
	{
		// WhatsApp's commands, one set per tab (MetroMainView), in the same bar.
		MetroMainView^ metro = ref new MetroMainView();
		WeakReference weak(this);
		metro->SetPage(_bar, [weak]()
		{
			if (MainPage^ page = weak.Resolve<MainPage>())
			{
				page->Frame->Navigate(SettingsPage::typeid);
			}
		});
		Host->Content = metro;
	}
	else
	{
		_bar->PrimaryCommands->Clear();
		_bar->SecondaryCommands->Clear();
		for (auto command : _zunePrimary)
		{
			_bar->PrimaryCommands->Append(command);
		}
		Host->Content = ref new ZuneMainView();
	}
}

void MainPage::OnSettingsClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Frame->Navigate(SettingsPage::typeid);
}
