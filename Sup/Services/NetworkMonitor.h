//
// NetworkMonitor.h
// Whether the phone reaches the internet (spec §7.1): WinRT's
// NetworkInformation, its connection profile at InternetAccess level. The
// setup wizard checks it before showing a step; changes go to the core as
// NetworkChanged (a reconnect at once on "up" instead of waiting out a
// backoff) and to whoever asked.
//
// NetworkStatusChanged fires on the thread pool; the value is read again and
// handed over on the UI thread, and only when it changed. UI thread only
// otherwise. Owned by AppHost for the process's life, so the handler's raw
// `this` never dangles.
//

#pragma once

#include <functional>
#include <utility>
#include <vector>

namespace Sup
{
	namespace Services
	{
		class NetworkMonitor
		{
		public:
			explicit NetworkMonitor(Windows::UI::Core::CoreDispatcher^ dispatcher);
			~NetworkMonitor();

			static bool HasInternet();
			// The phone's data connection is a slow one - GPRS, EDGE or CDMA 1x, a few tens of kbit/s
			// up - and not Wi-Fi. For what is sent: a 10 MB photo takes minutes there. False when
			// unknown (no profile, no mobile details), so a doubt keeps the full quality.
			static bool IsSlowMobile();
			// changed(up): on the UI thread, each time the value changes.
			void Start(std::function<void(bool up)> changed);
			bool IsUp() const { return _up; }
			// More listeners (a page while on screen), after Start's: like Start's,
			// on each change; a listener may unsubscribe from inside.
			int Subscribe(std::function<void(bool up)> fn);
			void Unsubscribe(int id);

		private:
			NetworkMonitor(const NetworkMonitor &);
			NetworkMonitor &operator=(const NetworkMonitor &);

			void OnStatusChanged();  // UI thread

			Windows::UI::Core::CoreDispatcher^ _dispatcher;
			Windows::Foundation::EventRegistrationToken _token;
			bool _started;
			bool _up;
			std::function<void(bool)> _changed;
			std::vector<std::pair<int, std::function<void(bool)> > > _listeners;
			int _nextListener;
		};
	}
}
