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
	_http = ref new Windows::Web::Http::HttpClient();
	// OSM's tile usage policy: an application says who it is.
	_http->DefaultRequestHeaders->UserAgent->ParseAdd(L"Sup-WindowsPhone/0.1");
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

Image^ LocationPage::MakeTile(int x, int y)
{
	auto tile = ref new Image();
	tile->Width = _tile + 0.6;  // a hair over its neighbours: no seams at fractional pixels
	tile->Height = _tile + 0.6;
	tile->Stretch = Windows::UI::Xaml::Media::Stretch::Fill;
	auto uri = ref new Uri(L"https://tile.openstreetmap.org/" + _zoom.ToString() + L"/" + x.ToString() + L"/" + y.ToString() + L".png");
	create_task(_http->GetBufferAsync(uri)).then([tile, uri](task<IBuffer^> t)
	{
		IBuffer^ bytes;
		try
		{
			bytes = t.get();
		}
		catch (Exception^ failed)
		{
			// Offline, or refused: the tile stays empty. Said aloud: a map of empty tiles has to be explained.
			OutputDebugStringW((L"LocationPage: tile " + uri->AbsoluteUri + L" failed, HRESULT (decimal) "
				+ ref new String(std::to_wstring(static_cast<unsigned>(failed->HResult)).c_str()) + L"\n")->Data());
			return;
		}
		auto stream = ref new InMemoryRandomAccessStream();
		create_task(stream->WriteAsync(bytes)).then([tile, stream](unsigned)
		{
			stream->Seek(0);
			auto picture = ref new BitmapImage();
			tile->Source = picture;
			return picture->SetSourceAsync(stream);
		}).then([](task<void> shown)
		{
			try
			{
				shown.get();
			}
			catch (Exception^)
			{
				// Not a picture.
			}
		});
	});
	return tile;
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
				tile = MakeTile(sup::data::wrapTile(x, _zoom), y);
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
