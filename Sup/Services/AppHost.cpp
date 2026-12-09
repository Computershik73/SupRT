//
// AppHost.cpp
//

#include "pch.h"
#include "Services\AppHost.h"
#include "Data\languages.h"
#include "Data\phonematch.h"
#include "Data\utf.h"

using namespace Sup::Services;
using namespace Platform;
using namespace Windows::Globalization;
using namespace Windows::Storage;
using namespace Windows::Foundation;
using namespace Windows::UI::Core;
using namespace Windows::UI::Xaml;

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
	host->_calls.Start();
	host->_tile.Start();
	host->_chats.Start();
	host->_contacts.Start();
	host->_callLog.Start();
	host->_messages.Start();
	host->_switch.Use(host->_background ? static_cast<CoreLink &>(host->_pipeLink) : static_cast<CoreLink &>(host->_link));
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
	  _background(_settings.Background()), _switching(false),
	  _client(_switch),
	  _calls(_client, _link),
	  _tile(_client, _localFolder),
	  _reader(DbPath(), [dispatcher](std::function<void()> fn)
	  {
		  // From the Reader's thread: CoreDispatcher is agile.
		  dispatcher->RunAsync(CoreDispatcherPriority::Normal, ref new DispatchedHandler([fn]() { fn(); }));
	  }),
	  _chats(_client, _localizer, _reader), _contacts(_client, _reader),
	  _callLog(_client, _localizer, _format, _settings, _reader), _messages(_client, _localizer, _reader)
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
	_callLog.Resume();
	_messages.SetForeground(true);
}

void AppHost::UseBackground(bool on, std::function<void(bool ok)> done)
{
	// Not mid-call either: the call's audio posts to this process's core.
	if (_switching || (!on && _pipeLink.DaemonConnected()) || _calls.Live())
	{
		done(false);
		return;
	}
	if (on == _background)
	{
		done(true);
		return;
	}
	_switching = true;
	_background = on;
	// The new link first: what pages post from now on waits in it, unopened,
	// behind the new Hello; the old core's frames no longer reach the client.
	_switch.Use(on ? static_cast<CoreLink &>(_pipeLink) : static_cast<CoreLink &>(_link));
	_client.Relink();
	_client.SetForeground(true);  // switched from a page: the app is in front
	AppHost *host = this;
	auto opened = [host, on, done](int result)
	{
		host->_switching = false;
		if (result != SUP_OK)
		{
			host->_client.Fail((on ? "the background daemon's pipe did not open: code " : "SupCore.dll did not open: code ") +
				std::to_string(result));
		}
		done(result == SUP_OK);
	};
	// Closed before the other opens: one core on sup.db.
	if (on)
	{
		_link.Close([host, opened]() { host->_pipeLink.Open(opened); });
	}
	else
	{
		_pipeLink.Close([host, opened]() { host->_link.Open(opened); });
	}
}

namespace
{
	// WaitForDaemon's poll; the timer's handler holds this state, Finish ends the cycle.
	struct DaemonWait
	{
		DaemonWait() : ticks(0) {}
		int ticks;
		DispatcherTimer^ timer;
		std::function<bool()> reached;
		std::function<void(bool)> done;

		void Finish(bool ok)
		{
			timer->Stop();
			timer = nullptr;
			done(ok);
		}
	};
}

void AppHost::WaitForDaemon(bool connected, std::function<void(bool ok)> done)
{
	AppHost *host = this;
	std::function<bool()> reached = [host, connected]()
	{
		const bool on = host->_pipeLink.DaemonConnected();
		return connected ? on && host->_client.IsReady() : !on;
	};
	if (reached())
	{
		done(true);
		return;
	}
	std::shared_ptr<DaemonWait> wait = std::make_shared<DaemonWait>();
	wait->reached = reached;
	wait->done = done;
	wait->timer = ref new DispatcherTimer();
	TimeSpan tick;
	tick.Duration = 500 * 10000LL;
	wait->timer->Interval = tick;
	wait->timer->Tick += ref new EventHandler<Object^>([wait](Object^, Object^)
	{
		if (wait->reached())
		{
			wait->Finish(true);
		}
		else if (++wait->ticks >= 30)  // 15 s
		{
			wait->Finish(false);
		}
	});
	wait->timer->Start();
}

Platform::String^ AppHost::ChatTitle(const std::string &jid, const std::string &title)
{
	const std::string &me = _client.CurrentState().me;
	if (!me.empty() && jid == sup::data::bareJid(me))
	{
		return _localizer.Get(L"SupSelfChat");
	}
	const std::wstring t = sup::data::utf16(title);
	return ref new Platform::String(t.c_str(), static_cast<unsigned>(t.size()));
}
