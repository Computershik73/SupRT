//
// LocationPage.xaml.cpp
//

#include "pch.h"
#include "Pages\LocationPage.xaml.h"
#include "Data\tilemath.h"
#include "Data\utf.h"
#include "Services\AppHost.h"

#include <algorithm>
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
using namespace Windows::Storage::Streams;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Media::Imaging;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	const double kNear = 0.00005;  // degrees, about 5 m: the pin is on the phone's position
	const int kStreetZoom = 16;    // where the map opens on a fix
	const int kPlaceZoom = 10;     // zoomed in at least this far, the centre means a place
	const int kMinZoom = 2, kMaxZoom = 18;  // OSM's tiles end at 19
	const double kPinchStep = 1.6;  // fingers this much apart (or 1 / it together): one level

	TimeSpan Seconds(int s)
	{
		TimeSpan t;
		t.Duration = s * 10000000LL;
		return t;
	}
}

LocationPage::LocationPage()
	: _has(false), _locating(false), _lat(0), _lon(0), _accuracy(0), _zoom(kMinZoom), _cx(0), _cy(0), _tile(256), _pinch(1)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	// A tile is 256 pixels: drawn 1.5 to a pixel on a dense screen, so the map's names can be read.
	const double scale = Windows::Graphics::Display::DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel;
	_tile = std::floor((std::min)(256.0, 384.0 / scale));
	_cx = sup::data::tileX(0, _zoom);
	_cy = sup::data::tileY(30, _zoom);
	WeakReference weak(this);
	_loader.reset(new TileLoader([weak](const sup::data::TileKey &key, String^ uri)
	{
		if (LocationPage^ self = weak.Resolve<LocationPage>())
		{
			self->OnTile(key, uri);
		}
	}));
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
	_loader.reset();  // not cached: nothing more to fetch for this page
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
			self->GoTo(at.Latitude, at.Longitude, kStreetZoom);
		}
		else
		{
			self->Show();
		}
	}, task_continuation_context::use_current());
}

void LocationPage::GoTo(double lat, double lon, int zoom)
{
	_zoom = zoom;
	_cx = sup::data::tileX(lon, zoom);
	_cy = sup::data::tileY(lat, zoom);
	_pinch = 1;
	Layout();
}

void LocationPage::Zoom(int by)
{
	const int zoom = (std::max)(kMinZoom, (std::min)(kMaxZoom, _zoom + by));
	_pinch = 1;
	if (zoom == _zoom)
	{
		return;
	}
	// The place under the pin stays under it.
	const double factor = std::pow(2.0, zoom - _zoom);
	_cx *= factor;
	_cy *= factor;
	_zoom = zoom;
	// Another level's tiles: none of the shown ones stays.
	Tiles->Children->Clear();
	_tiles.clear();
	Layout();
}

Image^ LocationPage::MakeTile()
{
	auto tile = ref new Image();
	tile->Width = _tile + 0.6;  // a hair over its neighbours: no seams at fractional pixels
	tile->Height = _tile + 0.6;
	tile->Stretch = Windows::UI::Xaml::Media::Stretch::Fill;
	return tile;  // its picture: OnTile
}

void LocationPage::OnTile(const sup::data::TileKey &key, String^ uri)
{
	if (key.z != _zoom)
	{
		return;  // zoomed since
	}
	// Every shown copy (the world repeats sideways when zoomed out).
	for (std::map<std::pair<int, int>, Image^>::iterator t = _tiles.begin(); t != _tiles.end(); ++t)
	{
		if (t->first.second == key.y && sup::data::wrapTile(t->first.first, _zoom) == key.x && t->second->Source == nullptr)
		{
			t->second->Source = ref new BitmapImage(ref new Uri(uri));
		}
	}
}

void LocationPage::Layout()
{
	const double w = MapArea->ActualWidth, h = MapArea->ActualHeight;
	if (w <= 0 || h <= 0)
	{
		return;  // OnMapSizeChanged comes
	}
	const int n = 1 << _zoom;
	_cy = (std::max)(0.0, (std::min)(static_cast<double>(n), _cy));
	_cx = std::fmod(std::fmod(_cx, n) + n, n);
	const int x0 = static_cast<int>(std::floor(_cx - w / 2 / _tile)), x1 = static_cast<int>(std::floor(_cx + w / 2 / _tile));
	const int y0 = static_cast<int>(std::floor(_cy - h / 2 / _tile)), y1 = static_cast<int>(std::floor(_cy + h / 2 / _tile));
	std::map<std::pair<int, int>, Image^> keep;
	for (int y = (std::max)(0, y0); y <= y1 && y < n; ++y)
	{
		for (int x = x0; x <= x1; ++x)
		{
			const std::pair<int, int> key(x, y);
			std::map<std::pair<int, int>, Image^>::iterator found = _tiles.find(key);
			Image^ tile;
			if (found != _tiles.end())
			{
				tile = found->second;
				_tiles.erase(found);
			}
			else
			{
				tile = MakeTile();
				Tiles->Children->Append(tile);
			}
			Canvas::SetLeft(tile, w / 2 + (x - _cx) * _tile);
			Canvas::SetTop(tile, h / 2 + (y - _cy) * _tile);
			keep[key] = tile;
		}
	}
	// What is left went off the screen.
	for (std::map<std::pair<int, int>, Image^>::iterator gone = _tiles.begin(); gone != _tiles.end(); ++gone)
	{
		unsigned at = 0;
		if (Tiles->Children->IndexOf(gone->second, &at))
		{
			Tiles->Children->RemoveAt(at);
		}
	}
	_tiles.swap(keep);
	// The tiles still without a picture, nearest the centre first: the loader's
	// list now (what scrolled away waits no more).
	std::vector<std::pair<double, sup::data::TileKey> > lacking;
	for (std::map<std::pair<int, int>, Image^>::iterator t = _tiles.begin(); t != _tiles.end(); ++t)
	{
		if (t->second->Source == nullptr)
		{
			const double dx = t->first.first + 0.5 - _cx, dy = t->first.second + 0.5 - _cy;
			lacking.push_back(std::make_pair(dx * dx + dy * dy,
				sup::data::TileKey(_zoom, sup::data::wrapTile(t->first.first, _zoom), t->first.second)));
		}
	}
	std::sort(lacking.begin(), lacking.end(), [](const std::pair<double, sup::data::TileKey> &a, const std::pair<double, sup::data::TileKey> &b)
	{
		return a.first < b.first;
	});
	std::vector<sup::data::TileKey> want;
	for (size_t i = 0; i < lacking.size(); ++i)
	{
		if (std::find(want.begin(), want.end(), lacking[i].second) == want.end())  // a copy of one already wanted
		{
			want.push_back(lacking[i].second);
		}
	}
	if (_loader)
	{
		_loader->Want(want);
	}
	if (_has)
	{
		Canvas::SetLeft(Me, w / 2 + (sup::data::tileX(_lon, _zoom) - _cx) * _tile - Me->Width / 2);
		Canvas::SetTop(Me, h / 2 + (sup::data::tileY(_lat, _zoom) - _cy) * _tile - Me->Height / 2);
		Me->Visibility = Windows::UI::Xaml::Visibility::Visible;
	}
	Show();
}

bool LocationPage::OnMine()
{
	return _has && std::fabs(sup::data::tileLat(_cy, _zoom) - _lat) < kNear
		&& std::fabs(sup::data::tileLon(_cx, _zoom) - _lon) < kNear;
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
	const bool place = _zoom >= kPlaceZoom;
	SendButton->IsEnabled = place;
	if (!place)
	{
		// The whole world under the pin is no place to send.
		SendText->Text = loc.Get(_locating ? L"Locating" : _has ? L"SendThisLocation" : L"LocationFailure");
		SendSub->Text = L"";
		return;
	}
	std::wostringstream where;
	where << std::fixed << std::setprecision(5) << sup::data::tileLat(_cy, _zoom) << L", " << sup::data::tileLon(_cx, _zoom);
	SendText->Text = loc.Get(L"SendThisLocation");
	SendSub->Text = ref new String(where.str().c_str());
}

void LocationPage::OnMapDelta(Object^ sender, ManipulationDeltaRoutedEventArgs^ e)
{
	(void) sender;
	_cx -= e->Delta.Translation.X / _tile;
	_cy -= e->Delta.Translation.Y / _tile;
	_pinch *= e->Delta.Scale;
	if (_pinch > kPinchStep)
	{
		Zoom(1);
	}
	else if (_pinch < 1 / kPinchStep)
	{
		Zoom(-1);
	}
	else
	{
		Layout();
	}
}

void LocationPage::OnMapCompleted(Object^ sender, ManipulationCompletedRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_pinch = 1;
}

void LocationPage::OnMapDoubleTapped(Object^ sender, DoubleTappedRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Zoom(1);
}

void LocationPage::OnMapSizeChanged(Object^ sender, SizeChangedEventArgs^ e)
{
	(void) sender;
	// Tiles reach past the map's room: cut there (the status bar's strip is above it).
	auto clip = ref new Windows::UI::Xaml::Media::RectangleGeometry();
	clip->Rect = Rect(0, 0, e->NewSize.Width, e->NewSize.Height);
	MapArea->Clip = clip;
	Layout();
}

void LocationPage::OnMineClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_has)
	{
		GoTo(_lat, _lon, kStreetZoom);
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
	const bool mine = OnMine();
	const double lat = mine ? _lat : sup::data::tileLat(_cy, _zoom);
	const double lon = mine ? _lon : sup::data::tileLon(_cx, _zoom);
	AppHost::Current().Client().SendLocation(_jid, static_cast<int64_t>(std::floor(lat * 1e7 + 0.5)),
		static_cast<int64_t>(std::floor(lon * 1e7 + 0.5)), std::string(), std::string());
	if (Frame != nullptr && Frame->CanGoBack)
	{
		Frame->GoBack();
	}
}
