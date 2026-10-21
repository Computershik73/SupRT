//
// MainPage.xaml.cpp
//

#include "pch.h"
#include "Pages\MainPage.xaml.h"
#include "Data\utf.h"
#include "Services\AppHost.h"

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
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Required;
}

void MainPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	(void) e;
	auto loader = ResourceLoader::GetForCurrentView(L"Resources");
	CoreText->Text = loader->GetString(L"SupCoreStarting");

	// The handler holds the page; OnNavigatedFrom clears it, so AppHost never
	// keeps a page alive past its time on screen.
	MainPage ^page = this;
	AppHost::Current().Client().StateChanged = [page]() { page->ShowState(); };
	ShowState();
}

void MainPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	(void) e;
	AppHost::Current().Client().StateChanged = nullptr;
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
