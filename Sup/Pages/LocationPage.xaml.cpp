//
// LocationPage.xaml.cpp
//

#include "pch.h"
#include "Pages\LocationPage.xaml.h"
#include "Data\utf.h"
#include "Services\AppHost.h"

#include <cmath>
#include <iomanip>
#include <sstream>

using namespace Sup::Pages;
using namespace Sup::Services;

using namespace concurrency;
using namespace Platform;
using namespace Windows::Devices::Geolocation;
using namespace Windows::Foundation;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls::Maps;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	const double kNear = 0.00005;   // degrees, about 5 m: the pin is on the phone's position
	const double kStreetZoom = 16;  // where the map opens on a fix
	const double kPlaceZoom = 10;   // zoomed in at least this far, the centre means a place

	TimeSpan Seconds(int s)
	{
		TimeSpan t;
		t.Duration = s * 10000000LL;
		return t;
	}

	Geopoint^ GeoAt(double lat, double lon)
	{
		BasicGeoposition at;
		at.Latitude = lat;
		at.Longitude = lon;
		at.Altitude = 0;
		return ref new Geopoint(at);
	}
}

LocationPage::LocationPage()
	: _has(false), _locating(false), _lat(0), _lon(0), _accuracy(0)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	MapControl::SetNormalizedAnchorPoint(Me, Windows::Foundation::Point(0.5f, 0.5f));
}

void LocationPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	Page::OnNavigatedTo(e);
	String^ jid = dynamic_cast<String^>(e->Parameter);
	_jid = jid != nullptr ? sup::data::utf8(jid->Data(), jid->Length()) : std::string();
	WeakReference weak(this);
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		LocationPage^ self = weak.Resolve<LocationPage>();
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			self->Frame->GoBack();
		}
	});
	Locate();
}

void LocationPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	Page::OnNavigatedFrom(e);
	HardwareButtons::BackPressed -= _backToken;
}

void LocationPage::Locate()
{
	if (_locating)
	{
		return;
	}
	_locating = true;
	Show();
	auto geo = ref new Geolocator();
	geo->DesiredAccuracyInMeters = ref new Platform::Box<unsigned int>(50);
	WeakReference weak(this);
	// A fix up to a minute old will do; at most 20 s to get one.
	create_task(geo->GetGeopositionAsync(Seconds(60), Seconds(20))).then([weak](task<Geoposition^> t)
	{
		Geoposition^ position;
		try
		{
			position = t.get();
		}
		catch (Exception^)
		{
			// Off in the phone's settings, or no fix in time.
		}
		LocationPage^ self = weak.Resolve<LocationPage>();
		if (self == nullptr)
		{
			return;
		}
		self->_locating = false;
		if (position != nullptr)
		{
			const BasicGeoposition at = position->Coordinate->Point->Position;
			self->_has = true;
			self->_lat = at.Latitude;
			self->_lon = at.Longitude;
			self->_accuracy = position->Coordinate->Accuracy;
			Geopoint^ here = GeoAt(at.Latitude, at.Longitude);
			MapControl::SetLocation(self->Me, here);
			self->Me->Visibility = Windows::UI::Xaml::Visibility::Visible;
			self->Map->TrySetViewAsync(here, kStreetZoom);
		}
		self->Show();
	}, task_continuation_context::use_current());
}

bool LocationPage::OnMine()
{
	const BasicGeoposition c = Map->Center->Position;
	return _has && std::fabs(c.Latitude - _lat) < kNear && std::fabs(c.Longitude - _lon) < kNear;
}

void LocationPage::Show()
{
	Localizer &loc = AppHost::Current().Localizer();
	if (OnMine())
	{
		SendText->Text = loc.Get(L"ShareLocation");
		SendSub->Text = loc.Get(L"AccurateTo") + L" " + loc.GetPlural(L"MetersPlural", static_cast<int64_t>(_accuracy + 0.5));
		SendButton->IsEnabled = true;
		return;
	}
	const bool place = _has || Map->ZoomLevel >= kPlaceZoom;
	SendButton->IsEnabled = place;
	if (!place)
	{
		// No fix (yet): the whole world under the pin is no place to send.
		SendText->Text = loc.Get(_locating ? L"Locating" : L"LocationFailure");
		SendSub->Text = L"";
		return;
	}
	const BasicGeoposition c = Map->Center->Position;
	std::wostringstream where;
	where << std::fixed << std::setprecision(5) << c.Latitude << L", " << c.Longitude;
	SendText->Text = loc.Get(L"SendThisLocation");
	SendSub->Text = ref new String(where.str().c_str());
}

void LocationPage::OnCenterChanged(MapControl^ sender, Object^ e)
{
	(void) sender;
	(void) e;
	Show();
}

void LocationPage::OnMineClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_has)
	{
		Map->TrySetViewAsync(GeoAt(_lat, _lon), kStreetZoom);
	}
	else
	{
		Locate();  // again: it may have been switched on meanwhile
	}
}

void LocationPage::OnSendClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	// The fix itself while the pin is on it; else the place under the pin.
	const BasicGeoposition c = Map->Center->Position;
	const bool mine = OnMine();
	const double lat = mine ? _lat : c.Latitude;
	const double lon = mine ? _lon : c.Longitude;
	AppHost::Current().Client().SendLocation(_jid, static_cast<int64_t>(std::floor(lat * 1e7 + 0.5)),
		static_cast<int64_t>(std::floor(lon * 1e7 + 0.5)), std::string(), std::string());
	if (Frame != nullptr && Frame->CanGoBack)
	{
		Frame->GoBack();
	}
}
