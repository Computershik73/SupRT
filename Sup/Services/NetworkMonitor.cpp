//
// NetworkMonitor.cpp
//

#include "pch.h"
#include "Services\NetworkMonitor.h"

using namespace Sup::Services;

using namespace Platform;
using namespace Windows::Networking::Connectivity;
using namespace Windows::UI::Core;

NetworkMonitor::NetworkMonitor(CoreDispatcher^ dispatcher)
	: _dispatcher(dispatcher), _started(false), _up(HasInternet()), _nextListener(0)
{
}

NetworkMonitor::~NetworkMonitor()
{
	if (_started)
	{
		NetworkInformation::NetworkStatusChanged -= _token;
	}
}

bool NetworkMonitor::HasInternet()
{
	ConnectionProfile^ profile = NetworkInformation::GetInternetConnectionProfile();
	return profile != nullptr && profile->GetNetworkConnectivityLevel() == NetworkConnectivityLevel::InternetAccess;
}

bool NetworkMonitor::IsSlowMobile()
{
	try
	{
		ConnectionProfile^ profile = NetworkInformation::GetInternetConnectionProfile();
		if (profile == nullptr || !profile->IsWwanConnectionProfile)
		{
			return false;  // Wi-Fi, or no profile
		}
		WwanConnectionProfileDetails^ details = profile->WwanConnectionProfileDetails;
		if (details == nullptr)
		{
			return false;
		}
		const WwanDataClass dataClass = details->GetCurrentDataClass();
		return dataClass == WwanDataClass::Gprs || dataClass == WwanDataClass::Edge ||
			dataClass == WwanDataClass::Cdma1xRtt;
	}
	catch (Exception^)
	{
		return false;
	}
}

void NetworkMonitor::Start(std::function<void(bool up)> changed)
{
	_changed = changed;
	if (_started)
	{
		return;
	}
	_started = true;
	NetworkMonitor *self = this;
	CoreDispatcher^ dispatcher = _dispatcher;
	_token = NetworkInformation::NetworkStatusChanged += ref new NetworkStatusChangedEventHandler([self, dispatcher](Object^)
	{
		dispatcher->RunAsync(CoreDispatcherPriority::Normal, ref new DispatchedHandler([self]()
		{
			self->OnStatusChanged();
		}));
	});
}

void NetworkMonitor::OnStatusChanged()
{
	const bool up = HasInternet();
	if (up == _up)
	{
		return;
	}
	_up = up;
	if (_changed)
	{
		_changed(up);
	}
	std::vector<std::pair<int, std::function<void(bool)> > > listeners = _listeners;
	for (size_t i = 0; i < listeners.size(); ++i)
	{
		listeners[i].second(up);
	}
}

int NetworkMonitor::Subscribe(std::function<void(bool up)> fn)
{
	_listeners.push_back(std::make_pair(++_nextListener, fn));
	return _nextListener;
}

void NetworkMonitor::Unsubscribe(int id)
{
	for (size_t i = 0; i < _listeners.size(); ++i)
	{
		if (_listeners[i].first == id)
		{
			_listeners.erase(_listeners.begin() + i);
			return;
		}
	}
}
