//
// MainPage.xaml.cpp
//

#include "pch.h"
#include "MainPage.xaml.h"

using namespace BoundsProbe;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI;
using namespace Windows::UI::ViewManagement;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Interop;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Shapes;

namespace
{
	std::wstring R(Rect r)
	{
		wchar_t b[96];
		swprintf_s(b, L"%.1f,%.1f %.1fx%.1f", r.X, r.Y, r.Width, r.Height);
		return b;
	}

	std::wstring N(double v)
	{
		wchar_t b[32];
		swprintf_s(b, L"%.1f", v);
		return b;
	}
}

MainPage::MainPage() : _core(false), _margin(false), _presenter(0), _changes(0), _keyboard(L"-")
{
	InitializeComponent();

	ApplicationView::GetForCurrentView()->VisibleBoundsChanged +=
		ref new TypedEventHandler<ApplicationView^, Object^>([this](ApplicationView^, Object^)
	{
		++_changes;
	});
	InputPane^ pane = InputPane::GetForCurrentView();
	pane->Showing += ref new TypedEventHandler<InputPane^, InputPaneVisibilityEventArgs^>(
		[this](InputPane^, InputPaneVisibilityEventArgs^ e)
	{
		_keyboard = L"showing " + R(e->OccludedRect);
	});
	pane->Hiding += ref new TypedEventHandler<InputPane^, InputPaneVisibilityEventArgs^>(
		[this](InputPane^, InputPaneVisibilityEventArgs^ e)
	{
		_keyboard = L"hiding " + R(e->OccludedRect);
	});

	auto timer = ref new DispatcherTimer();
	TimeSpan t;
	t.Duration = 2500000;
	timer->Interval = t;
	timer->Tick += ref new EventHandler<Object^>(this, &MainPage::OnTick);
	timer->Start();
}

// Ticks every 10 DIP, a label every 50: from the bottom on the left, from the
// top on the right. In the root's own coordinates.
void MainPage::OnSize(Object^, SizeChangedEventArgs^ e)
{
	Ruler->Children->Clear();
	const double w = e->NewSize.Width, h = e->NewSize.Height;
	for (int side = 0; side < 2; ++side)
	{
		for (int d = 0; d <= 400; d += 10)
		{
			const bool major = d % 50 == 0;
			auto line = ref new Rectangle();
			line->Width = major ? 34 : 14;
			line->Height = 1;
			line->Fill = ref new SolidColorBrush(side == 0 ? Colors::Yellow : Colors::Lime);
			Canvas::SetLeft(line, side == 0 ? 0 : w - line->Width);
			Canvas::SetTop(line, side == 0 ? h - d - (d == 0 ? 1 : 0) : d);
			Ruler->Children->Append(line);
			if (major && d > 0)
			{
				auto label = ref new TextBlock();
				label->FontSize = 10;
				label->Text = d.ToString();
				label->Foreground = line->Fill;
				Canvas::SetLeft(label, side == 0 ? 36 : w - 56);
				Canvas::SetTop(label, (side == 0 ? h - d : d) - 7);
				Ruler->Children->Append(label);
			}
		}
	}
}

void MainPage::OnTick(Object^, Object^)
{
	const Rect w = Window::Current->Bounds, v = ApplicationView::GetForCurrentView()->VisibleBounds;
	std::wstring s = std::wstring(_core ? L"UseCoreWindow" : L"UseVisible") + (_margin ? L" +room" : L"") +
		L"  changes " + std::to_wstring(_changes) +
		L"\nwindow  " + R(w) + L"\nvisible " + R(v) +
		L"\ntop " + N(v.Y - w.Y) + L"  bottom " + N((w.Y + w.Height) - (v.Y + v.Height)) +
		L"  left " + N(v.X - w.X) + L"  right " + N((w.X + w.Width) - (v.X + v.Width));
	try
	{
		const Point at = Root->TransformToVisual(nullptr)->TransformPoint(Point(0, 0));
		s += L"\nroot " + N(Root->ActualWidth) + L"x" + N(Root->ActualHeight) + L" at " + N(at.X) + L"," + N(at.Y);
	}
	catch (Exception^)
	{
	}
	s += L"\npane " + R(InputPane::GetForCurrentView()->OccludedRect) + L"\nlast " + _keyboard;
	s += L"\nbar " + std::wstring(Bar->Visibility == Windows::UI::Xaml::Visibility::Visible ? L"on" : L"off") +
		L" h " + N(Bar->ActualHeight) + L" opacity " + N(Bar->Opacity) +
		(Bar->ClosedDisplayMode == AppBarClosedDisplayMode::Minimal ? L" minimal" : L"");
	try
	{
		const Point at = Bar->TransformToVisual(nullptr)->TransformPoint(Point(0, 0));
		s += L" at " + N(at.X) + L"," + N(at.Y);
	}
	catch (Exception^)
	{
		s += L" (not in the tree)";
	}
	s += L"\npresenter margin " + std::to_wstring(_presenter) + L"  scale " +
		N(Windows::Graphics::Display::DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel);
	Info->Text = ref new String(s.c_str());
	if (_margin)
	{
		Room();
	}
}

// What Sup would do: the page ends where the chrome begins.
void MainPage::Room()
{
	const Rect w = Window::Current->Bounds, v = ApplicationView::GetForCurrentView()->VisibleBounds;
	Margin = _margin
		? Thickness(v.X - w.X, v.Y - w.Y, (w.X + w.Width) - (v.X + v.Width), (w.Y + w.Height) - (v.Y + v.Height))
		: Thickness(0);
}

void MainPage::OnMode(Object^, RoutedEventArgs^)
{
	_core = !_core;
	ApplicationView::GetForCurrentView()->SetDesiredBoundsMode(
		_core ? ApplicationViewBoundsMode::UseCoreWindow : ApplicationViewBoundsMode::UseVisible);
}

void MainPage::OnBar(Object^, RoutedEventArgs^)
{
	Bar->Visibility = Bar->Visibility == Windows::UI::Xaml::Visibility::Visible
		? Windows::UI::Xaml::Visibility::Collapsed : Windows::UI::Xaml::Visibility::Visible;
}

void MainPage::OnOpacity(Object^, RoutedEventArgs^)
{
	Bar->Opacity = Bar->Opacity < 1 ? 1 : 0.99;
}

void MainPage::OnMini(Object^, RoutedEventArgs^)
{
	Bar->ClosedDisplayMode = Bar->ClosedDisplayMode == AppBarClosedDisplayMode::Minimal
		? AppBarClosedDisplayMode::Compact : AppBarClosedDisplayMode::Minimal;
}

void MainPage::OnStatus(Object^, RoutedEventArgs^)
{
	StatusBar^ bar = StatusBar::GetForCurrentView();
	if (bar->OccludedRect.Height > 0)
	{
		bar->HideAsync();
	}
	else
	{
		bar->ShowAsync();
	}
}

void MainPage::OnRoom(Object^, RoutedEventArgs^)
{
	_margin = !_margin;
	Room();
}

void MainPage::OnPresenter(Object^, RoutedEventArgs^)
{
	_presenter = _presenter == 0 ? 60 : _presenter == 60 ? 120 : 0;
}

void MainPage::OnMenu(Object^ sender, RoutedEventArgs^)
{
	auto menu = ref new MenuFlyout();
	for (int i = 0; i < 4; ++i)
	{
		auto item = ref new MenuFlyoutItem();
		item->Text = "item " + (i + 1).ToString();
		menu->Items->Append(item);
	}
	if (_presenter > 0)
	{
		// From the page's resources: a Setter built in code with a boxed Thickness killed the app.
		auto style = safe_cast<Windows::UI::Xaml::Style^>(Resources->Lookup(_presenter == 60 ? "Pm60" : "Pm120"));
		menu->MenuFlyoutPresenterStyle = style;
	}
	// "menu A": the whole page as the target (no room above or below it).
	// "menu B": a line at the page's bottom; "menu C": a line near its top.
	auto button = safe_cast<Button^>(sender);
	String^ name = button->Content->ToString();
	if (name == "menu A")
	{
		menu->ShowAt(Root);
		return;
	}
	Anchor->Margin = Thickness(0, name == "menu B" ? Root->ActualHeight : 100, 0, 0);
	Anchor->UpdateLayout();
	menu->ShowAt(Anchor);
}
