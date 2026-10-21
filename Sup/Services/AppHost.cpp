//
// AppHost.cpp
//

#include "pch.h"
#include "Services\AppHost.h"

using namespace Sup::Services;
using namespace Windows::UI::Core;

AppHost *AppHost::s_current = nullptr;

void AppHost::Start(CoreDispatcher^ dispatcher)
{
	if (s_current != nullptr)
	{
		return;
	}
	s_current = new AppHost(dispatcher);  // process lifetime: never deleted (see InProcCoreLink.h)

	AppHost *host = s_current;
	host->_client.Hello();  // queued until the core is open
	host->_link.Open([host](int result)
	{
		if (result != SUP_OK)
		{
			host->_client.Fail("SupCore.dll did not open: code " + std::to_string(result));
		}
	});
}

AppHost &AppHost::Current()
{
	return *s_current;
}

AppHost::AppHost(CoreDispatcher^ dispatcher)
	: _link(dispatcher), _client(_link)
{
}

void AppHost::Suspend()
{
	_client.SetForeground(false);
	_client.Suspend();
}

void AppHost::Resume()
{
	_client.Resume();
	_client.SetForeground(true);
}
