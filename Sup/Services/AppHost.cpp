//
// AppHost.cpp
//

#include "pch.h"
#include "Services\AppHost.h"
#include "Data\languages.h"
#include "Data\utf.h"

using namespace Sup::Services;
using namespace Platform;
using namespace Windows::Globalization;
using namespace Windows::Storage;
using namespace Windows::UI::Core;

AppHost *AppHost::s_current = nullptr;

namespace
{
	// The core's sup.db (spec §6): LocalFolder\sup\sup.db, in UTF-8 for SQLite.
	std::string DbPath()
	{
		std::wstring path = ApplicationData::Current->LocalFolder->Path->Data();
		path += L"\\sup\\sup.db";
		return sup::data::utf8(path);
	}
}

void AppHost::Start(CoreDispatcher^ dispatcher)
{
	if (s_current != nullptr)
	{
		return;
	}
	s_current = new AppHost(dispatcher);  // process lifetime: never deleted (see InProcCoreLink.h)

	AppHost *host = s_current;
	// Network back: the core reconnects at once instead of waiting out a backoff.
	host->_network.Start([host](bool up) { host->_client.NetworkChanged(up); });
	// Logged out while past the wizard (unlinked on the phone, logged out
	// here): back to the wizard, from "sign in" (spec §7.4).
	host->_client.Subscribe([host]()
	{
		if (host->_client.IsReady() && host->_settings.SetupDone() &&
			host->_client.CurrentState().conn == sup::wire::Conn::LoggedOut)
		{
			host->_settings.SetSetupDone(false);
			App::ShowSetup();
		}
	});
	host->_reader.start();
	host->_chats.Start();
	host->_contacts.Start();
	host->_messages.Start();
	host->_client.Hello();  // queued until the core is open
	if (host->_background)
	{
		host->_pipeLink.Open([host](int result)
		{
			if (result != SUP_OK)
			{
				host->_client.Fail("the background daemon's pipe did not open: code " + std::to_string(result));
			}
		});
		return;
	}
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
	: _localFolder(sup::data::utf8(std::wstring(ApplicationData::Current->LocalFolder->Path->Data()))),
	  _format(_localizer), _network(dispatcher), _link(dispatcher), _pipeLink(dispatcher),
	  _background(_settings.Background()),
	  _activeLink(_background ? static_cast<CoreLink &>(_pipeLink) : static_cast<CoreLink &>(_link)),
	  _client(_activeLink),
	  _reader(DbPath(), [dispatcher](std::function<void()> fn)
	  {
		  // From the Reader's thread: CoreDispatcher is agile.
		  dispatcher->RunAsync(CoreDispatcherPriority::Normal, ref new DispatchedHandler([fn]() { fn(); }));
	  }),
	  _chats(_client, _localizer, _reader), _contacts(_client, _reader), _messages(_client, _localizer, _reader)
{
	// The chosen language; before the wizard's first choice, the phone's own
	// if Sup has it (not saved: the wizard saves what the person picks).
	String^ language = _settings.Language();
	if (language->IsEmpty())
	{
		String^ system = ApplicationLanguages::Languages->Size > 0 ? ApplicationLanguages::Languages->GetAt(0) : L"";
		const std::string tag = sup::data::defaultLanguage(sup::data::utf8(system->Data(), system->Length()));
		language = ref new String(sup::data::utf16(tag).c_str());
	}
	_localizer.SetLanguage(language);
}

void AppHost::Suspend()
{
	_client.SetForeground(false);
	_client.Suspend();
	_messages.SetForeground(false);
}

void AppHost::Resume()
{
	_client.Resume();
	_client.SetForeground(true);
	// The clock moved while suspended: make the times again, and catch up
	// with sup.db in case a hint went missing (spec §7.4).
	_chats.Resume();
	_contacts.Resume();
	_messages.SetForeground(true);
}
