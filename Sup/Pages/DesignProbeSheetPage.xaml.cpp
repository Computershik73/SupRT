//
// DesignProbeSheetPage.xaml.cpp
//

#include "pch.h"
#include "Pages\DesignProbeSheetPage.xaml.h"
#include "App.xaml.h"
#include "Controls\Motion.h"
#include "Controls\Overlay.h"

using namespace Sup::Pages;
using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Media::Animation;
using namespace Windows::UI::Xaml::Navigation;
using namespace Windows::UI::Xaml::Shapes;

namespace
{
	const wchar_t kMoveY[] = L"(UIElement.RenderTransform).(TranslateTransform.Y)";
	const double kMapRise = 200;   // the map's slide, DIP (spec §5)
	const double kSlide = 0.35;    // s
	const double kLeave = 0.25;    // s
	const double kFlick = 0.5;     // DIP/ms, at the finger's release
	const double kThrow = 1.0;     // DIP/ms, in a drag: the storyboard takes over
	const ULONGLONG kStall = 33;   // ms: two frames at 60

	// To the debugger's Output window, in order with the app's other lines:
	// a gap of over two frames in a drag, and where the sheet was.
	void LogGap(const wchar_t *what, ULONGLONG gap, double sheetY)
	{
		OutputDebugStringW((std::wstring(L"probe: D2 ") + what + L" gap " + std::to_wstring(gap) + L" ms at tick " +
			std::to_wstring(GetTickCount64()) + L", sheet y " + std::to_wstring(sheetY) + L'\n').c_str());
	}

	Line^ MapLine(double x1, double y1, double x2, double y2, Brush^ ink)
	{
		auto line = ref new Line();
		line->X1 = x1;
		line->Y1 = y1;
		line->X2 = x2;
		line->Y2 = y2;
		line->Stroke = ink;
		line->StrokeThickness = 2;
		return line;
	}
}

DesignProbeSheetPage::DesignProbeSheetPage()
	: _k(1.4), _closed(0), _frames(0), _begun(0), _firstFrame(0), _inText(L""), _dragText(L""), _dragging(false),
	_deltas(0), _lastDelta(0), _lastFrame(0), _deltaGap(0), _frameGap(0), _deltaStalls(0), _frameStalls(0),
	_leaving(false)
{
	InitializeComponent();
	NavigationCacheMode = Windows::UI::Xaml::Navigation::NavigationCacheMode::Disabled;
	auto ink = ref new SolidColorBrush(ColorHelper::FromArgb(0xFF, 0xB8, 0xB2, 0xA6));
	for (int i = 0; i <= 20; ++i)
	{
		MapLines->Children->Append(MapLine(i * 100, 0, i * 100, 2000, ink));
		MapLines->Children->Append(MapLine(0, i * 100, 2000, i * 100, ink));
	}
	auto mid = safe_cast<Brush^>(Application::Current->Resources->Lookup(L"PhoneMidBrush"));
	for (int i = 1; i <= 10; ++i)
	{
		auto row = ref new StackPanel();
		row->Margin = Thickness(0, 0, 0, 9.6);
		auto name = ref new TextBlock();
		name->Text = L"place " + i.ToString();
		name->FontSize = 18.14;
		auto kind = ref new TextBlock();
		kind->Text = L"cafe · " + (i * 40).ToString() + L" m";
		kind->FontSize = 14.933;
		kind->Foreground = mid;
		row->Children->Append(name);
		row->Children->Append(kind);
		Nearby->Children->Append(row);
	}

	WeakReference weak(this);
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		DesignProbeSheetPage^ self = weak.Resolve<DesignProbeSheetPage>();
		if (self == nullptr || self->_frames != 0)
		{
			return;
		}
		// Kept for the page's life: it counts the entrance's frames, then the drags'.
		self->_renderToken = CompositionTarget::Rendering += ref new EventHandler<Object^>([weak](Object^, Object^)
		{
			if (DesignProbeSheetPage^ page = weak.Resolve<DesignProbeSheetPage>())
			{
				page->OnFrame();
			}
		});
	});
}

void DesignProbeSheetPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	Page::OnNavigatedTo(e);
	if (auto k = dynamic_cast<String^>(e->Parameter))
	{
		_k = _wtof(k->Data());
	}
	Backdrop->Source = Sup::App::TakeBackdrop();  // the probes' page as it was: the map comes in over it
	Backdrop->Margin = Thickness(0, Sup::App::BackdropTop() - Margin.Top, 0, 0);  // Margin: Controls/BarRoom's
	WeakReference weak(this);
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		if (Sup::Controls::Overlay::Any())
		{
			return;  // a layer is up (Controls/Overlay): its Back
		}
		DesignProbeSheetPage^ self = weak.Resolve<DesignProbeSheetPage>();
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			self->Leave();
		}
	});
}

void DesignProbeSheetPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	Page::OnNavigatedFrom(e);
	HardwareButtons::BackPressed -= _backToken;
	CompositionTarget::Rendering -= _renderToken;
	if (_board != nullptr)
	{
		_board->Stop();
		_board = nullptr;
	}
}

void DesignProbeSheetPage::OnSized(Object^ sender, SizeChangedEventArgs^ e)
{
	(void) sender;
	const double height = e->NewSize.Height;
	Sheet->Height = height * 0.65;
	_closed = height * 0.30;
	// The middle of the map's room above the open sheet; the map's own move
	// keeps it there when the sheet closes (half of 30 % is the room's growth / 2).
	Pin->Margin = Thickness(0, height * 0.35 / 2 - 40, 0, 0);
}

void DesignProbeSheetPage::OnFrame()
{
	const ULONGLONG now = GetTickCount64();
	++_frames;
	if (_frames == 2)
	{
		ComeIn();
	}
	else if (_frames > 2 && _firstFrame == 0)
	{
		_firstFrame = now;
	}
	if (_dragging)
	{
		const ULONGLONG gap = now - _lastFrame;
		_frameGap = (std::max)(_frameGap, gap);
		if (gap > kStall)
		{
			++_frameStalls;
			LogGap(L"frame", gap, SheetMove()->Y);
		}
	}
	_lastFrame = now;
}

TranslateTransform^ DesignProbeSheetPage::SheetMove()
{
	return safe_cast<TranslateTransform^>(Sheet->RenderTransform);
}

TranslateTransform^ DesignProbeSheetPage::MapMove()
{
	return safe_cast<TranslateTransform^>(MapLayer->RenderTransform);
}

void DesignProbeSheetPage::ShowInfo()
{
	Info->Text = _inText + _dragText;
}

void DesignProbeSheetPage::ComeIn()
{
	const double sheetSeconds = kSlide * _k;
	_board = ref new Storyboard();
	Motion::AddFade(_board, MapLayer, 0, 1, 0, 0.01);
	Motion::AddSlide(_board, MapLayer, ref new String(kMoveY), kMapRise, 0, 0, kSlide);
	Motion::AddFade(_board, Sheet, 0, 1, 0, 0.01);
	Motion::AddSlide(_board, Sheet, ref new String(kMoveY), Sheet->Height, 0, 0, sheetSeconds);
	_begun = GetTickCount64();
	WeakReference weak(this);
	Storyboard^ board = _board;
	_board->Completed += ref new EventHandler<Object^>([weak, board](Object^, Object^)
	{
		DesignProbeSheetPage^ self = weak.Resolve<DesignProbeSheetPage>();
		if (self == nullptr || self->_board != board)
		{
			return;
		}
		const ULONGLONG now = GetTickCount64();
		board->Stop();  // Stop first, then the final values: written while the board held them, they were lost to Stop (the phone, 2026-11-13).
		self->MapLayer->Opacity = 1;
		self->Sheet->Opacity = 1;
		self->Place(0);
		self->_board = nullptr;
		const ULONGLONG first = self->_firstFrame != 0 ? self->_firstFrame : now;
		self->_inText = L"k = " + self->_k.ToString() +
			L"\nfirst frame after " + static_cast<int>(first - self->_begun).ToString() + L" ms" +
			L"\nin: " + static_cast<int>(now - self->_begun).ToString() +
			L" ms (planned " + static_cast<int>(kSlide * self->_k * 1000 + 0.5).ToString() + L")";
		self->ShowInfo();
	});
	_board->Begin();
}

void DesignProbeSheetPage::Place(double sheetY)
{
	SheetMove()->Y = sheetY;
	MapMove()->Y = sheetY * 0.5;
}

void DesignProbeSheetPage::Settle(double sheetY, double seconds)
{
	_board = ref new Storyboard();
	Motion::AddSlide(_board, Sheet, ref new String(kMoveY), SheetMove()->Y, sheetY, 0, seconds);
	Motion::AddSlide(_board, MapLayer, ref new String(kMoveY), MapMove()->Y, sheetY * 0.5, 0, seconds);
	WeakReference weak(this);
	Storyboard^ board = _board;
	_board->Completed += ref new EventHandler<Object^>([weak, board, sheetY](Object^, Object^)
	{
		DesignProbeSheetPage^ self = weak.Resolve<DesignProbeSheetPage>();
		if (self == nullptr || self->_board != board)
		{
			return;
		}
		board->Stop();  // first: see ComeIn
		self->Place(sheetY);
		self->_board = nullptr;
	});
	_board->Begin();
}

void DesignProbeSheetPage::OnSheetStarted(Object^ sender, ManipulationStartedRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	// The counts are kept from drag to drag: a stumble is rare, and its
	// numbers are still there after the drags that follow it.
	_dragging = true;
	_lastDelta = GetTickCount64();
	_lastFrame = _lastDelta;
}

void DesignProbeSheetPage::OnSheetDelta(Object^ sender, ManipulationDeltaRoutedEventArgs^ e)
{
	(void) sender;
	if (_leaving)
	{
		return;
	}
	const ULONGLONG now = GetTickCount64();
	const ULONGLONG gap = now - _lastDelta;
	_deltaGap = (std::max)(_deltaGap, gap);
	if (gap > kStall)
	{
		++_deltaStalls;
		LogGap(L"delta", gap, SheetMove()->Y);
	}
	_lastDelta = now;
	++_deltas;
	if (_board != nullptr)
	{
		// Caught mid-move: keep the sheet where the eye sees it (a running
		// animation's value is what the property reads).
		const double seen = SheetMove()->Y;
		_board->Stop();
		_board = nullptr;
		MapLayer->Opacity = 1;
		Sheet->Opacity = 1;
		Place(seen);
	}
	const double v = e->Velocities.Linear.Y;
	if (v > kThrow || v < -kThrow)
	{
		Settle(v > 0 ? _closed : 0, kSlide);
		e->Complete();  // OnSheetCompleted leaves the board alone
		return;
	}
	double y = SheetMove()->Y + e->Delta.Translation.Y;
	y = y < 0 ? 0 : (y > _closed ? _closed : y);
	Place(y);
}

void DesignProbeSheetPage::OnSheetCompleted(Object^ sender, ManipulationCompletedRoutedEventArgs^ e)
{
	(void) sender;
	if (_dragging)
	{
		_dragging = false;
		_dragText = L"\nall drags: " + _deltas.ToString() + L" deltas, longest gap " + static_cast<int>(_deltaGap).ToString() +
			L" ms (" + _deltaStalls.ToString() + L" over 33)\nframes: longest gap " + static_cast<int>(_frameGap).ToString() +
			L" ms (" + _frameStalls.ToString() + L" over 33)";
		ShowInfo();
	}
	if (_leaving || _board != nullptr)
	{
		return;
	}
	const double v = e->Velocities.Linear.Y;
	const double y = SheetMove()->Y;
	const double to = v > kFlick ? _closed : (v < -kFlick ? 0 : (y > _closed / 2 ? _closed : 0));
	Settle(to, kSlide);
}

void DesignProbeSheetPage::Leave()
{
	if (_leaving)
	{
		return;
	}
	_leaving = true;
	if (_board != nullptr)
	{
		const double seen = SheetMove()->Y;
		_board->Stop();
		MapLayer->Opacity = 1;
		Sheet->Opacity = 1;
		Place(seen);
	}
	_board = ref new Storyboard();
	Motion::AddSlideAway(_board, Sheet, ref new String(kMoveY), SheetMove()->Y, Sheet->Height, 0, kLeave);
	Motion::AddSlideAway(_board, MapLayer, ref new String(kMoveY), MapMove()->Y, MapMove()->Y + kMapRise, 0, kLeave);
	Motion::AddFade(_board, MapLayer, 1, 0, kLeave - 0.01, 0.01);
	_board->Completed += ref new EventHandler<Object^>([](Object^, Object^)
	{
		Sup::App::GoBackQuietly();  // the page under the picture: no step to the eye
	});
	_board->Begin();
}
