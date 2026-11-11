//
// MainPage.xaml.cpp
//

#include "pch.h"
#include "Pages\MainPage.xaml.h"
#include "Pages\SettingsPage.xaml.h"

using namespace Sup::Pages;

using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Navigation;

MainPage::MainPage()
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Required;
	WeakReference weak(this);
	View->SetPage(safe_cast<Windows::UI::Xaml::Controls::CommandBar^>(BottomAppBar), [weak]()
	{
		if (MainPage^ page = weak.Resolve<MainPage>())
		{
			page->Frame->Navigate(SettingsPage::typeid);
		}
	});
}

void MainPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	// A launch or the wizard's end: the view's intro; back from another page: none.
	if (e->NavigationMode == NavigationMode::New)
	{
		String^ from = dynamic_cast<String^>(e->Parameter);
		if (from != nullptr && String::CompareOrdinal(from, L"setup") == 0)
		{
			View->IntroFromSetup();
		}
		else
		{
			View->Intro();
		}
	}
}
