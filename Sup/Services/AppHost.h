//
// AppHost.h
// The app's composition root (spec §7.1): owns the services for the life of
// the process. Pages take what they need from AppHost::Current() and never
// create services themselves.
//
// UI thread only. The instance is a plain static pointer set once in Start,
// not a function-local static: MSVC 2013 does not make those thread-safe.
//

#pragma once

#include "Services\ControlClient.h"
#include "Services\InProcCoreLink.h"
#include "Services\Localizer.h"
#include "Services\NetworkMonitor.h"
#include "Services\Settings.h"

namespace Sup
{
	namespace Services
	{
		class AppHost
		{
		public:
			// App::OnLaunched, once, on the UI thread: builds the services and
			// opens the core off the UI thread.
			static void Start(Windows::UI::Core::CoreDispatcher^ dispatcher);
			static AppHost &Current();

			ControlClient &Client() { return _client; }
			Services::Settings &Settings() { return _settings; }
			Services::Localizer &Localizer() { return _localizer; }
			NetworkMonitor &Network() { return _network; }

			void Suspend();
			void Resume();

		private:
			explicit AppHost(Windows::UI::Core::CoreDispatcher^ dispatcher);
			AppHost(const AppHost &);
			AppHost &operator=(const AppHost &);

			static AppHost *s_current;

			Services::Settings _settings;
			Services::Localizer _localizer;  // in Settings' language from the start
			NetworkMonitor _network;
			InProcCoreLink _link;
			ControlClient _client;  // after _link: it registers itself as the link's sink
		};
	}
}
