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
	: _dispatcher(dispatcher), _started(false), _up(HasInternet())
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
}
