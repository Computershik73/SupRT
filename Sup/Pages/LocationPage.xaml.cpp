//
// LocationPage.xaml.cpp
//

#include "pch.h"
#include "Pages\LocationPage.xaml.h"
#include "App.xaml.h"
#include "Controls\Motion.h"
#include "Data\tilemath.h"
#include "Data\utf.h"
#include "Services\AppHost.h"
#include "Controls\Overlay.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

using namespace Sup::Controls;
using namespace Sup::Pages;
using namespace Sup::Services;

using namespace concurrency;
using namespace Platform;
using namespace Windows::Devices::Geolocation;
using namespace Windows::Foundation;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Media::Animation;
using namespace Windows::UI::Xaml::Media::Imaging;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	const double kNear = 0.00005;  // degrees, about 5 m: the pin is on the phone's position
	const int kStreetZoom = 16;    // where the map opens on a fix
	const int kPlaceZoom = 10;     // zoomed in at least this far, the centre means a place
	const int kMinZoom = 2, kMaxZoom = 18;  // OSM's tiles end at 19
	const double kPinchStep = 1.6;  // fingers this much apart (or 1 / it together): one level

	// The sheet's moves: probe D2 (Pages/DesignProbeSheetPage.xaml.h).
	const wchar_t kMoveY[] = L"(UIElement.RenderTransform).(TranslateTransform.Y)";
	const double kMapRise = 200;   // the map's slide, DIP (spec §5)
	const double kSlide = 0.35;    // s
	const double kSheetIn = kSlide * 1.4;  // k = 1.4, the author's pick
	const double kLeave = 0.25;    // s
	const double kFlick = 0.5;     // DIP/ms, at the finger's release
	const double kThrow = 1.0;     // DIP/ms, in a drag: the storyboard takes over
	const double kLift = 16;       // the pin over the place while the map moves, DIP (10 in the mock-up)
	const double kPinHeight = 44.8;  // the pin's head and leg (the XAML)

	TimeSpan Seconds(int s)
	{
		TimeSpan t;
		t.Duration = s * 10000000LL;
		return t;
	}

	String^ Text(const std::string &utf8)
	{
		return ref new String(sup::data::utf16(utf8).c_str());
	}

	// "a · b", either alone, or "".
	String^ Join(String^ a, String^ b)
	{
		if (a->IsEmpty())
		{
			return b;
		}
		return b->IsEmpty() ? a : a + L" · " + b;
	}

	// "120 m" to a kilometre, then "3 km": as near as a place nearby needs.
	String^ Distance(Localizer &loc, double metres)
	{
		if (metres < 950)
		{
			return loc.GetPlural(L"MetersPlural", static_cast<int64_t>(std::floor(metres / 10 + 0.5)) * 10);
		}
		return loc.GetPlural(L"KilometersPlural", static_cast<int64_t>(std::floor(metres / 1000 + 0.5)));
	}
}

LocationPage::LocationPage()
	: _has(false), _locating(false), _lat(0), _lon(0), _accuracy(0), _zoom(kMinZoom), _cx(0), _cy(0), _tile(256),
	_pinch(1), _pinY(0), _finder(new NoPlaceFinder()), _asked(0), _picked(false), _searching(false), _sought(false),
	_waiting(false), _closed(0), _frames(0), _leaving(false)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	IsTabStop = true;  // the page takes the focus off the search line: the keyboard goes down
	// A tile is 256 pixels: drawn 1.5 to a pixel on a dense screen, so the map's names can be read.
	const double scale = Windows::Graphics::Display::DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel;
	_tile = std::floor((std::min)(256.0, 384.0 / scale));
	_cx = sup::data::tileX(0, _zoom);
	_cy = sup::data::tileY(30, _zoom);
	Localizer &loc = AppHost::Current().Localizer();
	FindText->Text = loc.Get(L"SupFindPlace");
	SendText->Text = loc.Get(L"Send");
	SearchBox->PlaceholderText = loc.Get(L"SupPlaceHint");
	WeakReference weak(this);
	_loader.reset(new TileLoader([weak](const sup::data::TileKey &key, String^ uri)
	{
		if (LocationPage^ self = weak.Resolve<LocationPage>())
		{
			self->OnTile(key, uri);
		}
	}));
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		LocationPage^ self = weak.Resolve<LocationPage>();
		if (self == nullptr || self->_frames != 0)
		{
			return;
		}
		// Counts frames until the entrance begins (OnFrame), then goes.
		self->_renderToken = CompositionTarget::Rendering += ref new EventHandler<Object^>([weak](Object^, Object^)
		{
			if (LocationPage^ page = weak.Resolve<LocationPage>())
			{
				page->OnFrame();
			}
		});
	});
}

void LocationPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	Page::OnNavigatedTo(e);
	String^ jid = dynamic_cast<String^>(e->Parameter);
	_jid = jid != nullptr ? sup::data::utf8(jid->Data(), jid->Length()) : std::string();
	Backdrop->Source = Sup::App::TakeBackdrop();  // the chat as it was: the map comes in over it
	Backdrop->Margin = Thickness(0, Sup::App::BackdropTop() - Margin.Top, 0, 0);  // Margin: Controls/BarRoom's
	WeakReference weak(this);
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		if (Sup::Controls::Overlay::Any())
		{
			return;  // a layer is up (Controls/Overlay): its Back
		}
		LocationPage^ self = weak.Resolve<LocationPage>();
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			if (self->_searching)
			{
				self->Search(false);
			}
			else
			{
				self->Leave();
			}
		}
	});
	Show();
	Locate();
}

void LocationPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	Page::OnNavigatedFrom(e);
	HardwareButtons::BackPressed -= _backToken;
	CompositionTarget::Rendering -= _renderToken;
	if (_board != nullptr)
	{
		_board->Stop();
		_board = nullptr;
	}
	_loader.reset();  // not cached: nothing more to fetch for this page
	++_asked;         // nor to hear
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
			if (!self->_picked)  // a place picked meanwhile stays
			{
				self->_here = Services::Place();
				self->GoTo(at.Latitude, at.Longitude, kStreetZoom);
				self->Ask();
			}
			else
			{
				self->Layout();  // the phone's dot
			}
		}
		else
		{
			self->Show();
		}
	}, task_continuation_context::use_current());
}

void LocationPage::GoTo(double lat, double lon, int zoom)
{
	if (zoom != _zoom)
	{
		// Another level's tiles: none of the shown ones stays.
		Tiles->Children->Clear();
		_tiles.clear();
	}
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
	const double w = MapGroup->ActualWidth, h = MapGroup->ActualHeight;
	if (w <= 0 || h <= 0 || _pinY <= 0)
	{
		return;  // OnSized and OnMapSizeChanged come
	}
	// The pin's point is at (w / 2, _pinY) of the map group, not its centre.
	const int n = 1 << _zoom;
	_cy = (std::max)(0.0, (std::min)(static_cast<double>(n), _cy));
	_cx = std::fmod(std::fmod(_cx, n) + n, n);
	const int x0 = static_cast<int>(std::floor(_cx - w / 2 / _tile)), x1 = static_cast<int>(std::floor(_cx + w / 2 / _tile));
	const int y0 = static_cast<int>(std::floor(_cy - _pinY / _tile)), y1 = static_cast<int>(std::floor(_cy + (h - _pinY) / _tile));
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
			Canvas::SetTop(tile, _pinY + (y - _cy) * _tile);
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
	// The tiles still without a picture, nearest the pin first: the loader's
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
		Canvas::SetTop(Me, _pinY + (sup::data::tileY(_lat, _zoom) - _cy) * _tile - Me->Height / 2);
		Me->Visibility = Windows::UI::Xaml::Visibility::Visible;
	}
	Show();
}

bool LocationPage::OnMine()
{
	return _has && std::fabs(sup::data::tileLat(_cy, _zoom) - _lat) < kNear
		&& std::fabs(sup::data::tileLon(_cx, _zoom) - _lon) < kNear;
}

void LocationPage::PinPoint(double &lat, double &lon)
{
	// The fix itself while the pin is on it; else the place under the pin.
	const bool mine = OnMine();
	lat = mine ? _lat : sup::data::tileLat(_cy, _zoom);
	lon = mine ? _lon : sup::data::tileLon(_cx, _zoom);
}

void LocationPage::Show()
{
	Localizer &loc = AppHost::Current().Localizer();
	const bool mine = OnMine();
	String^ accuracy = mine ? loc.Get(L"AccurateTo") + L" " + loc.GetPlural(L"MetersPlural", static_cast<int64_t>(_accuracy + 0.5))
		: ref new String();
	String^ title;
	String^ sub;
	if (_picked)
	{
		title = Text(_place.name.empty() ? _place.address : _place.name);
		sub = Join(_place.name.empty() ? ref new String() : Text(_place.address), Text(_place.locality));
	}
	else if (!_here.address.empty())
	{
		title = Text(_here.address);
		sub = Join(Text(_here.locality), accuracy);
	}
	else if (mine)
	{
		title = loc.Get(L"ShareLocation");
		sub = accuracy;
	}
	else if (_zoom < kPlaceZoom)
	{
		// The whole world under the pin is no place to send.
		title = loc.Get(_locating ? L"Locating" : _has ? L"SendThisLocation" : L"LocationFailure");
		sub = ref new String();
	}
	else
	{
		std::wostringstream where;
		where << std::fixed << std::setprecision(5) << sup::data::tileLat(_cy, _zoom) << L", " << sup::data::tileLon(_cx, _zoom);
		title = loc.Get(L"SendThisLocation");
		sub = ref new String(where.str().c_str());
	}
	Title->Text = title;
	Sub->Text = sub;
	const bool can = _picked || mine || _zoom >= kPlaceZoom;
	SendButton->IsEnabled = can;
	SendButton->Opacity = can ? 1.0 : 0.4;
}

void LocationPage::ShowList()
{
	Localizer &loc = AppHost::Current().Localizer();
	Rows->Children->Clear();
	const std::vector<Services::Place> &list = _searching ? _found : _nearby;
	if (_searching)
	{
		ListHead->Text = !_sought ? ref new String() : _waiting ? loc.GetLower(L"SearchingPlaces")
			: list.empty() ? loc.GetLower(L"NoPlacesFound") : loc.GetLower(L"PlacesTitle");
	}
	else
	{
		ListHead->Text = loc.GetLower(L"NearbyPlaces");
	}
	const bool shown = _searching ? _sought : !list.empty();
	ListPart->Visibility = shown ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	double lat, lon;
	PinPoint(lat, lon);
	auto mid = safe_cast<Brush^>(Application::Current->Resources->Lookup(L"PhoneMidBrush"));
	auto light = ref new Windows::UI::Xaml::Media::FontFamily(L"ms-appx:///Assets/Fonts/SegoeWP.ttc#Segoe WP L");
	auto tilt = safe_cast<Windows::UI::Xaml::Style^>(Application::Current->Resources->Lookup(L"WaTiltButtonStyle"));
	WeakReference weak(this);
	for (size_t i = 0; i < list.size(); ++i)
	{
		const Services::Place place = list[i];
		auto name = ref new TextBlock();
		name->Text = Text(place.name.empty() ? place.address : place.name);
		name->FontSize = 22.4;
		name->FontFamily = light;
		name->TextTrimming = TextTrimming::CharacterEllipsis;
		auto kind = ref new TextBlock();
		kind->Text = Join(Text(place.kind), Distance(loc, sup::data::distanceMetres(lat, lon, place.lat, place.lon)));
		kind->FontSize = 14.933;
		kind->Foreground = mid;
		kind->TextTrimming = TextTrimming::CharacterEllipsis;
		auto text = ref new StackPanel();
		text->Children->Append(name);
		text->Children->Append(kind);
		auto row = ref new Button();
		row->Style = tilt;
		row->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Stretch;
		row->Margin = Thickness(0, 0, 0, 8);
		row->Content = text;
		row->Click += ref new RoutedEventHandler([weak, place](Object^, RoutedEventArgs^)
		{
			if (LocationPage^ self = weak.Resolve<LocationPage>())
			{
				self->Pick(place);
			}
		});
		Rows->Children->Append(row);
	}
}

void LocationPage::Ask()
{
	const unsigned id = ++_asked;  // an answer still to come about another point is dropped
	if (!OnMine() && _zoom < kPlaceZoom)
	{
		_here = Services::Place();
		_nearby.clear();
		Show();
		ShowList();
		return;
	}
	double lat, lon;
	PinPoint(lat, lon);
	WeakReference weak(this);
	_finder->Around(lat, lon, [weak, id](const Services::Place &here, const std::vector<Services::Place> &nearby)
	{
		LocationPage^ self = weak.Resolve<LocationPage>();
		if (self == nullptr || self->_asked != id)
		{
			return;
		}
		self->_here = here;
		self->_nearby = nearby;
		self->Show();
		self->ShowList();
	});
}

void LocationPage::Pick(const Sup::Services::Place &place)
{
	++_asked;  // what was asked about the old point is no longer wanted
	_picked = true;
	_place = place;
	_here = Services::Place();
	if (_searching)
	{
		Search(false);
	}
	GoTo(place.lat, place.lon, (std::max)(_zoom, kStreetZoom));
}

void LocationPage::Search(bool on)
{
	if (on == _searching)
	{
		return;
	}
	_searching = on;
	_sought = false;
	_waiting = false;
	_found.clear();
	const Windows::UI::Xaml::Visibility shown = Windows::UI::Xaml::Visibility::Visible, hidden = Windows::UI::Xaml::Visibility::Collapsed;
	Head->Visibility = on ? hidden : shown;
	Buttons->Visibility = on ? hidden : shown;
	SearchBox->Visibility = on ? shown : hidden;
	ShowList();
	if (on)
	{
		SearchBox->Text = L"";
		// After the layout that shows it: a collapsed box takes no focus.
		WeakReference weak(this);
		Dispatcher->RunAsync(Windows::UI::Core::CoreDispatcherPriority::Low, ref new Windows::UI::Core::DispatchedHandler([weak]()
		{
			LocationPage^ self = weak.Resolve<LocationPage>();
			if (self != nullptr && self->_searching)
			{
				self->SearchBox->Focus(Windows::UI::Xaml::FocusState::Programmatic);
			}
		}));
		Halt();
		Settle(0);  // open: room for the answer
	}
	else
	{
		Focus(Windows::UI::Xaml::FocusState::Programmatic);  // the keyboard down
		Halt();
		Settle(_closed);
	}
}

void LocationPage::OnSearchKey(Object^ sender, KeyRoutedEventArgs^ e)
{
	(void) sender;
	if (e->Key != Windows::System::VirtualKey::Enter)
	{
		return;
	}
	e->Handled = true;
	String^ text = SearchBox->Text;
	if (text->IsEmpty())
	{
		return;
	}
	Focus(Windows::UI::Xaml::FocusState::Programmatic);  // the keyboard down: the answer is under it
	_sought = true;
	_waiting = true;
	_found.clear();
	ShowList();
	double lat, lon;
	PinPoint(lat, lon);
	const unsigned id = ++_asked;
	WeakReference weak(this);
	_finder->Search(sup::data::utf8(text->Data(), text->Length()), lat, lon, [weak, id](const std::vector<Services::Place> &found)
	{
		LocationPage^ self = weak.Resolve<LocationPage>();
		if (self == nullptr || self->_asked != id || !self->_searching)
		{
			return;
		}
		self->_waiting = false;
		self->_found = found;
		self->ShowList();
	});
}

void LocationPage::Lift(bool up)
{
	auto move = safe_cast<TranslateTransform^>(Pin->RenderTransform);
	const double from = move->Y;  // a lift under way: where the eye sees it
	if (_lift != nullptr)
	{
		_lift->Stop();
		_lift = nullptr;
	}
	move->Y = from;
	const double to = up ? -kLift : 0;
	if (from == to)
	{
		return;
	}
	_lift = ref new Storyboard();
	Motion::AddSlide(_lift, Pin, ref new String(kMoveY), from, to, 0, up ? 0.15 : 0.25);
	WeakReference weak(this);
	Storyboard^ board = _lift;
	_lift->Completed += ref new EventHandler<Object^>([weak, board, to](Object^, Object^)
	{
		LocationPage^ self = weak.Resolve<LocationPage>();
		if (self == nullptr || self->_lift != board)
		{
			return;
		}
		board->Stop();  // first, then the end value: see the header
		safe_cast<TranslateTransform^>(self->Pin->RenderTransform)->Y = to;
		self->_lift = nullptr;
	});
	Motion::Begin(_lift);
}

void LocationPage::OnMapStarted(Object^ sender, ManipulationStartedRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	++_asked;  // the point is going: so is what was asked about it
	_picked = false;
	_here = Services::Place();
	Lift(true);
	Show();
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
	Lift(false);
	Ask();
}

void LocationPage::OnMapDoubleTapped(Object^ sender, DoubleTappedRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	const bool place = _zoom >= kPlaceZoom;
	Zoom(1);
	if (!place && _zoom >= kPlaceZoom && !_picked)
	{
		Ask();  // only now a place
	}
}

void LocationPage::OnMapSizeChanged(Object^ sender, SizeChangedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Layout();
}

void LocationPage::OnSized(Object^ sender, SizeChangedEventArgs^ e)
{
	(void) sender;
	const double w = e->NewSize.Width, h = e->NewSize.Height;
	Sheet->Height = h * 0.65;
	_closed = h * 0.30;
	// The map group reaches half the travel above the page: at rest (the sheet
	// down) it is moved down by that much, and its top must not show.
	MapGroup->Margin = Thickness(0, -_closed / 2, 0, 0);
	// The middle of the map's room above the open sheet, in the group; the
	// group's own move keeps it in the middle when the sheet goes down.
	_pinY = _closed / 2 + h * 0.35 / 2;
	Canvas::SetLeft(Pin, w / 2 - Pin->Width / 2);
	Canvas::SetTop(Pin, _pinY - kPinHeight);
	auto clip = ref new RectangleGeometry();
	clip->Rect = Rect(0, 0, static_cast<float>(w), static_cast<float>(h));  // the status bar's strip is above
	Root->Clip = clip;
	if (_board == nullptr && _frames > 2 && !_leaving)
	{
		Put(SheetMove()->Y > 0 ? _closed : 0);  // the same end of a new travel
	}
	Layout();
}

void LocationPage::OnFrame()
{
	if (++_frames == 2)
	{
		CompositionTarget::Rendering -= _renderToken;
		_frames = 3;
		ComeIn();
	}
}

TranslateTransform^ LocationPage::SheetMove()
{
	return safe_cast<TranslateTransform^>(Lower->RenderTransform);
}

TranslateTransform^ LocationPage::MapMove()
{
	return safe_cast<TranslateTransform^>(MapGroup->RenderTransform);
}

void LocationPage::Put(double sheetY)
{
	SheetMove()->Y = sheetY;
	MapMove()->Y = sheetY * 0.5;
}

void LocationPage::Halt()
{
	if (_board == nullptr)
	{
		return;
	}
	// A running animation's value is what the property reads.
	const double seen = SheetMove()->Y;
	_board->Stop();
	_board = nullptr;
	MapGroup->Opacity = 1;
	Lower->Opacity = 1;
	Put(seen);
}

void LocationPage::ComeIn()
{
	const double rest = _closed;  // the sheet comes in to rest down, the map's room the upper 65 %
	_board = ref new Storyboard();
	Motion::AddFade(_board, MapGroup, 0, 1, 0, 0.01);
	Motion::AddSlide(_board, MapGroup, ref new String(kMoveY), rest / 2 + kMapRise, rest / 2, 0, kSlide);
	Motion::AddFade(_board, Lower, 0, 1, 0, 0.01);
	Motion::AddSlide(_board, Lower, ref new String(kMoveY), rest + Lower->ActualHeight, rest, 0, kSheetIn);
	WeakReference weak(this);
	Storyboard^ board = _board;
	_board->Completed += ref new EventHandler<Object^>([weak, board, rest](Object^, Object^)
	{
		LocationPage^ self = weak.Resolve<LocationPage>();
		if (self == nullptr || self->_board != board)
		{
			return;
		}
		board->Stop();  // first, then the end values: see the header
		self->MapGroup->Opacity = 1;
		self->Lower->Opacity = 1;
		self->Put(rest);
		self->_board = nullptr;
	});
	Motion::Begin(_board);
}

void LocationPage::Settle(double sheetY)
{
	_board = ref new Storyboard();
	Motion::AddSlide(_board, Lower, ref new String(kMoveY), SheetMove()->Y, sheetY, 0, kSlide);
	Motion::AddSlide(_board, MapGroup, ref new String(kMoveY), MapMove()->Y, sheetY * 0.5, 0, kSlide);
	WeakReference weak(this);
	Storyboard^ board = _board;
	_board->Completed += ref new EventHandler<Object^>([weak, board, sheetY](Object^, Object^)
	{
		LocationPage^ self = weak.Resolve<LocationPage>();
		if (self == nullptr || self->_board != board)
		{
			return;
		}
		board->Stop();  // first: see the header
		self->Put(sheetY);
		self->_board = nullptr;
	});
	Motion::Begin(_board);
}

void LocationPage::OnSheetStarted(Object^ sender, ManipulationStartedRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Halt();  // caught mid-move: the drag starts where the eye sees the sheet
}

void LocationPage::OnSheetDelta(Object^ sender, ManipulationDeltaRoutedEventArgs^ e)
{
	(void) sender;
	if (_leaving)
	{
		return;
	}
	Halt();
	const double v = e->Velocities.Linear.Y;
	if (v > kThrow || v < -kThrow)
	{
		Settle(v > 0 ? _closed : 0);
		e->Complete();  // OnSheetCompleted leaves the board alone
		return;
	}
	double y = SheetMove()->Y + e->Delta.Translation.Y;
	y = y < 0 ? 0 : (y > _closed ? _closed : y);
	Put(y);
}

void LocationPage::OnSheetCompleted(Object^ sender, ManipulationCompletedRoutedEventArgs^ e)
{
	(void) sender;
	if (_leaving || _board != nullptr)
	{
		return;
	}
	const double v = e->Velocities.Linear.Y;
	const double y = SheetMove()->Y;
	Settle(v > kFlick ? _closed : (v < -kFlick ? 0 : (y > _closed / 2 ? _closed : 0)));
}

void LocationPage::Leave()
{
	if (_leaving)
	{
		return;
	}
	_leaving = true;
	Focus(Windows::UI::Xaml::FocusState::Programmatic);  // the keyboard down, if up
	Halt();
	_board = ref new Storyboard();
	Motion::AddSlideAway(_board, Lower, ref new String(kMoveY), SheetMove()->Y, SheetMove()->Y + Lower->ActualHeight, 0, kLeave);
	Motion::AddSlideAway(_board, MapGroup, ref new String(kMoveY), MapMove()->Y, MapMove()->Y + kMapRise, 0, kLeave);
	Motion::AddFade(_board, MapGroup, 1, 0, kLeave - 0.01, 0.01);
	_board->Completed += ref new EventHandler<Object^>([](Object^, Object^)
	{
		Sup::App::GoBackQuietly();  // the chat under the picture: no step to the eye
	});
	Motion::Begin(_board);
}

void LocationPage::OnMineClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_has)
	{
		_picked = false;
		_here = Services::Place();
		GoTo(_lat, _lon, kStreetZoom);
		Ask();
	}
	else
	{
		Locate();  // again: it may have been switched on meanwhile
	}
}

void LocationPage::OnFindClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Search(true);
}

void LocationPage::OnSendClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_leaving)
	{
		return;
	}
	double lat, lon;
	std::string name, address;
	if (_picked)
	{
		lat = _place.lat;
		lon = _place.lon;
		name = _place.name;
		address = _place.address;
		if (!_place.locality.empty())
		{
			address += (address.empty() ? "" : ", ") + _place.locality;
		}
	}
	else
	{
		PinPoint(lat, lon);
		address = _here.address;
		if (!_here.locality.empty())
		{
			address += (address.empty() ? "" : ", ") + _here.locality;
		}
	}
	AppHost::Current().Client().SendLocation(_jid, static_cast<int64_t>(std::floor(lat * 1e7 + 0.5)),
		static_cast<int64_t>(std::floor(lon * 1e7 + 0.5)), name, address);
	Leave();
}
