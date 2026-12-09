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

// A line per family and weight; "Sup WP" is Segoe WP renamed, so that only the
// package can answer for it (the phone has its own Segoe WP).
void MainPage::OnFont(Object^, RoutedEventArgs^)
{
	using Windows::UI::Text::FontWeight;
	using Windows::UI::Text::FontWeights;
	if (Fonts->Children->Size == 0)
	{
		struct Line { const wchar_t *family; int weight; };
		const wchar_t *const ttc = L"ms-appx:///Assets/Fonts/SupWP.ttc#";
		const wchar_t *const orig = L"ms-appx:///Assets/Fonts/SegoeWP.ttc#";
		const std::wstring lines[][2] = {
			{ L"Segoe WP", L"" },
			{ std::wstring(ttc) + L"Sup WP", L"" },
			{ std::wstring(orig) + L"Segoe WP", L"" },
		};
		const int weights[] = { 300, 350, 400, 600, 700 };
		auto add = [this](const std::wstring &family, int weight)
		{
			auto t = ref new TextBlock();
			t->FontFamily = ref new Windows::UI::Xaml::Media::FontFamily(ref new String(family.c_str()));
			FontWeight w;
			w.Weight = static_cast<unsigned short>(weight);
			t->FontWeight = w;
			t->FontSize = 15;
			t->Foreground = ref new SolidColorBrush(Colors::White);
			const size_t hash = family.find(L'#');
			t->Text = ref new String((L"Hamburg \x0416\x0449 0123 " + std::to_wstring(weight) + L" " +
				(hash == std::wstring::npos ? family : family.substr(family.rfind(L'/') + 1))).c_str());
			Fonts->Children->Append(t);
		};
		for (const auto &line : lines)
		{
			for (int w : weights)
			{
				add(line[0], w);
			}
		}
		// By the faces' own names, at the normal weight: only SemiLight's works.
		add(std::wstring(ttc) + L"Sup WP Light", 400);
		add(std::wstring(ttc) + L"Sup WP SemiLight", 400);
		add(std::wstring(ttc) + L"Sup WP Semibold", 400);
		// Sup's collection: its one-face families, and a list with the emoji font.
		add(std::wstring(orig) + L"Segoe WP L", 400);
		add(std::wstring(orig) + L"Segoe WP SL", 400);
		add(std::wstring(orig) + L"Segoe WP SB", 400);
		add(std::wstring(orig) + L"Segoe WP SB, ms-appx:///Assets/Fonts/TwemojiMozilla.ttf#Twemoji Mozilla", 400);
		safe_cast<TextBlock^>(Fonts->Children->GetAt(Fonts->Children->Size - 1))->Text = L"list \xD83D\xDE00 1\xFE0F\x20E3 Hamburg";
		// Weights between the faces: the phone's family against the package's.
		add(L"Segoe WP", 500);
		add(std::wstring(orig) + L"Segoe WP", 500);
		add(L"Segoe WP SemiLight", 200);
		add(std::wstring(orig) + L"Segoe WP SL", 200);
		add(L"Segoe WP SemiLight", 700);
		add(std::wstring(orig) + L"Segoe WP SL", 700);
		// One face in a file of its own, and a name nobody has.
		add(L"ms-appx:///Assets/Fonts/SupWP-Bold.ttf#Sup WP", 400);
		add(std::wstring(ttc) + L"No Such", 400);
	}
	Fonts->Visibility = Windows::UI::Xaml::Visibility::Visible;
}

void MainPage::OnFontsTapped(Object^, Windows::UI::Xaml::Input::TappedRoutedEventArgs^)
{
	Fonts->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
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
