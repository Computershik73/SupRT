//
// MainPage.xaml.cpp
//

#include "pch.h"
#include "Pages\MainPage.xaml.h"
#include "Data\utf.h"
#include "Services\AppHost.h"
#include "Services\SelfTest.h"

using namespace Sup::Pages;
using namespace Sup::Services;

using namespace Platform;
using namespace Windows::ApplicationModel::Resources;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	const wchar_t *ConnName(sup::wire::Conn conn)
	{
		switch (conn)
		{
		case sup::wire::Conn::LoggedOut:  return L"logged out";
		case sup::wire::Conn::Connecting: return L"connecting";
		case sup::wire::Conn::Pairing:    return L"pairing";
		case sup::wire::Conn::Open:       return L"open";
		case sup::wire::Conn::Offline:    return L"offline";
		}
		return L"?";
	}
}

MainPage::MainPage()
	: _subscription(0)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Required;
	// The subscription holds the page while it is on screen, Loaded to
	// Unloaded - not OnNavigatedTo/From: the frame calls OnNavigatedFrom at
	// every suspension (GetNavigationState) and no OnNavigatedTo follows on
	// resume, so the page would hear the core no more. AppHost never keeps a
	// page alive past its time on screen.
	WeakReference weak(this);
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		MainPage^ page = weak.Resolve<MainPage>();
		if (page == nullptr)
		{
			return;
		}
		if (page->_subscription == 0)
		{
			page->_subscription = AppHost::Current().Client().Subscribe([page]() { page->ShowState(); });
		}
		page->ShowState();
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (MainPage^ page = weak.Resolve<MainPage>())
		{
			AppHost::Current().Client().Unsubscribe(page->_subscription);
			page->_subscription = 0;
		}
	});
}

void MainPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	(void) e;
	// Not a Loc.Key: ShowState overwrites this text.
	CoreText->Text = AppHost::Current().Localizer().Get(L"SupCoreStarting");
}

void MainPage::ShowState()
{
	ControlClient &client = AppHost::Current().Client();
	if (!client.Failure().empty())
	{
		CoreText->Text = ref new String(sup::data::utf16(client.Failure()).c_str());
		return;
	}
	if (!client.IsReady())
	{
		return;
	}

	std::wstring core = L"SupCore ABI " + std::to_wstring(sup_core_abi()) +
		L", protocol " + std::to_wstring(sup::wire::kProtocolVersion);
	CoreText->Text = ref new String(core.c_str());

	const sup::wire::State &state = client.CurrentState();
	std::wstring text = std::wstring(L"state: ") + ConnName(state.conn);
	if (!state.error.empty())
	{
		text += L" - " + sup::data::utf16(state.error);
	}
	StateText->Text = ref new String(text.c_str());
}


void MainPage::OnSelfTestClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	SelfTestButton->IsEnabled = false;
	SelfTestText->Text = L"...";
	// Both halves answer on the UI thread, maybe after the page is gone: the
	// callbacks hold it weakly. The app's checks first, then the core's.
	WeakReference weak(this);
	RunAppSelfTest([weak](const std::string &app)
	{
		AppHost::Current().Client().SelfTest([weak, app](const std::string &core)
		{
			std::string report = "app:\n" + app + "core:\n" + core;
			size_t start = 0;
			while (start < report.size())
			{
				size_t end = report.find('\n', start);
				if (end == std::string::npos)
				{
					end = report.size();
				}
				std::wstring line = L"SELFTEST " + sup::data::utf16(report.substr(start, end - start)) + L"\n";
				OutputDebugStringW(line.c_str());
				start = end + 1;
			}
			MainPage ^page = weak.Resolve<MainPage>();
			if (page != nullptr)
			{
				page->ShowSelfTest(report);
			}
		});
	});
}

void MainPage::ShowSelfTest(const std::string &report)
{
	SelfTestText->Text = ref new String(sup::data::utf16(report).c_str());
	SelfTestButton->IsEnabled = true;
}
