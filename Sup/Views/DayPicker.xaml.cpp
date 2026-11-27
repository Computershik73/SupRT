//
// DayPicker.xaml.cpp
//

#include "pch.h"
#include "Views\DayPicker.xaml.h"
#include "Controls\Motion.h"
#include "Services\AppHost.h"

using namespace Sup::Views;
using namespace Sup::Services;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media::Animation;

namespace
{
	const double kGap = 10.4;        // between tiles (the phone's 25 px / 2.4)
	const double kMonthHeight = 54.2;
	const double kMonthFont = 25.333;
	const double kDayFont = 42.667;
	// The words' place in a tile is the same for any size (Start's and Settings'
	// jump lists, 1080p / 2.4, 2026-11-27): 26 px from the left, the baseline
	// 27 px over the bottom. Margins in proportion to the size put a day's
	// number 40 px in.
	const double kInset = 9.6;
	const double kMonthBottom = 3.5;
	const double kDayBottom = 0.5;
	const double kRollUp = 0.3;      // s, an open month's days rolling up
	const int kAcross = 4;
	const double kStagger = 0.03;    // s between the months coming in
	const double kFadeOut = 0.15;
	const double kUnreached = 0.4;   // a day too far to be read in
}

DayPicker::DayPicker()
	: _inSight(0), _sightMonth(0), _open(-1), _shown(false), _side(0)
{
	InitializeComponent();
	Visibility = Windows::UI::Xaml::Visibility::Collapsed;
}

Button^ DayPicker::Tile(String^ text, bool on, double fontSize, double bottom)
{
	auto words = ref new TextBlock();
	words->Text = text;
	words->FontFamily = safe_cast<Media::FontFamily^>(Application::Current->Resources->Lookup(L"WaSemiboldTextFontFamily"));
	words->FontSize = fontSize;
	words->TextWrapping = TextWrapping::NoWrap;
	words->TextTrimming = TextTrimming::CharacterEllipsis;
	words->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Bottom;
	words->Margin = Thickness(kInset, 0, kInset, bottom);
	words->Style = safe_cast<Windows::UI::Xaml::Style^>(Resources->Lookup(on ? L"DayPickerOnTextStyle" : L"DayPickerOffTextStyle"));
	auto face = ref new Border();
	face->Style = safe_cast<Windows::UI::Xaml::Style^>(Resources->Lookup(on ? L"DayPickerOnStyle" : L"DayPickerOffStyle"));
	face->Child = words;
	auto tile = ref new Button();
	tile->Style = safe_cast<Windows::UI::Xaml::Style^>(Application::Current->Resources->Lookup(L"WaTiltButtonStyle"));
	tile->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Stretch;
	tile->Content = face;
	// A Button leaves its Tapped unhandled: it would reach Root's OnShadeTapped and close the picker.
	tile->Tapped += ref new Windows::UI::Xaml::Input::TappedEventHandler([](Object^, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e)
	{
		e->Handled = true;
	});
	return tile;
}

Button^ DayPicker::MakeMonth(size_t m)
{
	const sup::data::PickerMonth &month = _months[m];
	Button^ tile = Tile(AppHost::Current().Format().MonthTitle(_days[month.first].day), m == _sightMonth, kMonthFont, kMonthBottom);
	tile->Height = kMonthHeight;
	tile->Margin = Thickness(0, 0, 0, kGap);
	WeakReference weak(this);
	tile->Click += ref new RoutedEventHandler([weak, m](Object^, RoutedEventArgs^)
	{
		if (DayPicker^ self = weak.Resolve<DayPicker>())
		{
			self->Toggle(m);
		}
	});
	return tile;
}

FrameworkElement^ DayPicker::MakeDays(size_t m)
{
	const sup::data::PickerMonth &month = _months[m];
	const size_t count = month.end - month.first;
	// Tiles and gaps as columns of their own: one gap between any two.
	auto grid = ref new Grid();
	for (int c = 0; c < 2 * kAcross - 1; ++c)
	{
		auto column = ref new ColumnDefinition();
		column->Width = GridLength(c % 2 == 0 ? _side : kGap);
		grid->ColumnDefinitions->Append(column);
	}
	const size_t rows = (count + kAcross - 1) / kAcross;
	for (size_t r = 0; r < rows; ++r)
	{
		auto row = ref new RowDefinition();
		row->Height = GridLength(_side + kGap);
		grid->RowDefinitions->Append(row);
	}
	WeakReference weak(this);
	for (size_t i = 0; i < count; ++i)
	{
		const size_t at = month.first + i;
		const int64_t day = _days[at].day;
		const int number = sup::data::pickerDate(day).day;
		Button^ tile = Tile(number.ToString(), day == _inSight, kDayFont, kDayBottom);
		tile->Height = _side;
		tile->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Top;
		Grid::SetColumn(tile, static_cast<int>(2 * (i % kAcross)));
		Grid::SetRow(tile, static_cast<int>(i / kAcross));
		if (!_reach[at])
		{
			tile->Opacity = kUnreached;
			tile->IsEnabled = false;
		}
		const int64_t firstId = _days[at].firstId;
		tile->Click += ref new RoutedEventHandler([weak, firstId](Object^, RoutedEventArgs^)
		{
			DayPicker^ self = weak.Resolve<DayPicker>();
			if (self == nullptr || !self->_shown)
			{
				return;
			}
			std::function<void(int64_t)> picked = self->Picked;
			self->Hide();
			if (picked)
			{
				picked(firstId);
			}
		});
		grid->Children->Append(tile);
	}
	return grid;
}

void DayPicker::Show(const std::vector<sup::data::MessageDay> &days, const std::vector<bool> &reach, int64_t inSight)
{
	_days = days;
	_reach = reach;
	_months = sup::data::pickerMonths(_days);
	_inSight = inSight;
	_sightMonth = sup::data::pickerMonthOf(_months, _days, inSight);
	_open = -1;
	_openDays = nullptr;
	Rows->Children->Clear();
	_monthTiles.clear();
	for (size_t m = 0; m < _months.size(); ++m)
	{
		Button^ tile = MakeMonth(m);
		_monthTiles.push_back(tile);
		Rows->Children->Append(tile);
	}
	_shown = true;
	IsHitTestVisible = true;
	Root->Opacity = 1;
	Visibility = Windows::UI::Xaml::Visibility::Visible;
	UpdateLayout();
	// The month in sight in the middle of the screen, or as near as the list goes.
	double offset = 0;
	if (_sightMonth < _monthTiles.size())
	{
		const double top = _monthTiles[_sightMonth]->TransformToVisual(Rows)->TransformPoint(Point(0, 0)).Y;
		offset = (std::min)(Scroller->ScrollableHeight, (std::max)(0.0, top - (Scroller->ViewportHeight - kMonthHeight) / 2));
		Scroller->ChangeView(nullptr, offset, nullptr, true);
	}
	BoardIn(offset);
}

void DayPicker::BoardIn(double offset)
{
	// The months in sight come in one after another from the top; the others are there.
	auto board = ref new Storyboard();
	std::vector<UIElement^> moved;
	const double height = Scroller->ViewportHeight;
	int order = 0;
	for (size_t m = 0; m < _monthTiles.size(); ++m)
	{
		const double top = _monthTiles[m]->TransformToVisual(Rows)->TransformPoint(Point(0, 0)).Y - offset;
		if (top + kMonthHeight < 0 || top > height)
		{
			continue;
		}
		Sup::Controls::Motion::AddBoardIn(board, _monthTiles[m], kStagger * order++);
		moved.push_back(_monthTiles[m]);
	}
	Sup::Controls::Motion::AddFade(board, Shade, 0, 0.9, 0, 0.15);
	Sup::Controls::Motion::BeginTurnstile(board, moved);
}

void DayPicker::Hide()
{
	if (!_shown)
	{
		return;
	}
	_shown = false;
	IsHitTestVisible = false;
	auto board = ref new Storyboard();
	Sup::Controls::Motion::AddFade(board, Root, 1, 0, 0, kFadeOut);
	WeakReference weak(this);
	board->Completed += ref new EventHandler<Object^>([weak](Object^ sender, Object^)
	{
		safe_cast<Storyboard^>(sender)->Stop();
		DayPicker^ self = weak.Resolve<DayPicker>();
		if (self == nullptr || self->_shown)
		{
			return;  // shown again meanwhile
		}
		self->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
		self->Rows->Children->Clear();
		self->_monthTiles.clear();
		self->_openDays = nullptr;
	});
	// The end value before Begin (a write at a board's end does not show on the phone).
	Root->Opacity = 0;
	Sup::Controls::Motion::Begin(board);
	if (Hidden)
	{
		Hidden();
	}
}

void DayPicker::Toggle(size_t m)
{
	if (!_shown)
	{
		return;
	}
	// Another opens at once, unrolling under its month, while the open one
	// rolls up with the rows under it following (RollUp).
	const bool again = _open == static_cast<int>(m);
	FrameworkElement^ old = _openDays;
	_openDays = nullptr;
	_open = -1;
	unsigned int oldAt = 0;
	const bool closing = old != nullptr && Rows->Children->IndexOf(old, &oldAt);
	const double oldHeight = closing ? old->ActualHeight : 0;
	unsigned int at = 0;
	if (!again && _side > 0 && Rows->Children->IndexOf(_monthTiles[m], &at))
	{
		FrameworkElement^ days = MakeDays(m);
		Rows->Children->InsertAt(at + 1, days);
		_openDays = days;
		_open = static_cast<int>(m);
		Rows->UpdateLayout();  // laid out at its size before it rolls (Motion::Roll)
		Sup::Controls::Motion::Roll(days, true, []() {});
		// A month opened near the bottom: its days brought into sight, where
		// they will stand once the one above has rolled up.
		const double lift = closing && oldAt < at ? oldHeight : 0;
		const double bottom = days->TransformToVisual(Rows)->TransformPoint(Point(0, 0)).Y + days->ActualHeight - lift;
		const double monthTop = _monthTiles[m]->TransformToVisual(Rows)->TransformPoint(Point(0, 0)).Y - lift;
		const double end = Scroller->VerticalOffset + Scroller->ViewportHeight;
		if (bottom > end)
		{
			Scroller->ChangeView(nullptr, (std::min)(monthTop, bottom - Scroller->ViewportHeight), nullptr, false);
		}
	}
	if (closing)
	{
		RollUp(old);  // after the new days are in: they follow it up too when below
	}
}

void DayPicker::RollUp(FrameworkElement^ days)
{
	// Not Motion::Roll's way out (the call log's): there the rows under it stand
	// still while its clip speeds up and then jump up at once - here it lagged
	// and just vanished (the user, 2026-11-27). The clip rolls up as it opens,
	// slowing down, and the rows under it ride up with its bottom edge on their
	// RenderTransforms (the height is never animated: Motion::Roll says why).
	unsigned int at = 0;
	if (!Rows->Children->IndexOf(days, &at))
	{
		return;
	}
	const double height = days->ActualHeight;
	auto scale = ref new Windows::UI::Xaml::Media::ScaleTransform();
	auto clip = ref new Windows::UI::Xaml::Media::RectangleGeometry();
	clip->Rect = Rect(0, 0, static_cast<float>(days->ActualWidth), static_cast<float>(height));
	clip->Transform = scale;
	days->Clip = clip;
	// The end values before Begin (a write at a board's end does not show on the
	// phone): rolled up, and the rows at rest where they stand once it is out.
	scale->ScaleY = 0;
	auto board = ref new Storyboard();
	Sup::Controls::Motion::AddSlide(board, scale, L"ScaleY", 1, 0, 0, kRollUp);
	for (unsigned int i = at + 1; i < Rows->Children->Size; ++i)
	{
		auto shift = ref new Windows::UI::Xaml::Media::TranslateTransform();
		Rows->Children->GetAt(i)->RenderTransform = shift;
		Sup::Controls::Motion::AddSlide(board, shift, L"Y", 0, -height, 0, kRollUp);
	}
	WeakReference weak(this);
	board->Completed += ref new EventHandler<Object^>([weak, days](Object^ sender, Object^)
	{
		// Out of the rows and the shifts back to 0 in one go: the same picture.
		if (DayPicker^ self = weak.Resolve<DayPicker>())
		{
			unsigned int at = 0;
			if (self->Rows->Children->IndexOf(days, &at))
			{
				self->Rows->Children->RemoveAt(at);
			}
		}
		safe_cast<Storyboard^>(sender)->Stop();
	});
	board->Begin();
}

void DayPicker::OnShadeTapped(Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Hide();  // a tap beside the tiles (theirs stop at the tiles: Tile)
}

void DayPicker::OnRowsSized(Object^ sender, SizeChangedEventArgs^ e)
{
	(void) sender;
	_side = (e->NewSize.Width - (kAcross - 1) * kGap) / kAcross;
}
