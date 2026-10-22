//
// MainPage.xaml.cpp
//

#include "pch.h"
#include "Pages\MainPage.xaml.h"
#include "Services\AppHost.h"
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
	}
}

void MainPage::ShowStyle()
{
	// The Metro view comes in its own step; until then every style is Zune's.
	const int style = 0;
	if (style == _style)
	{
		return;
	}
	_style = style;
	Host->Content = ref new ZuneMainView();
}

void MainPage::OnSettingsClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
}
