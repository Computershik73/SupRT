//
// DesignProbePage.xaml.cpp
//

#include "pch.h"
#include "Pages\DesignProbePage.xaml.h"
#include "Pages\DesignProbeSheetPage.xaml.h"
#include "App.xaml.h"
#include "Controls\Motion.h"

using namespace Sup::Pages;
using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Graphics::Display;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media;

namespace
{
	enum Tab { kD1, kD2, kD3, kD4, kD5, kD6 };

	const wchar_t *const kD1Modes[] = { L"off", L"ViewChanged", L"ViewChanging" };
	const double kD2Ks[] = { 1.0, 1.4, 1.8 };
	const double kD1Photo = 240;  // the photo's height, DIP

	AppBarButton^ MakeButton(String^ label, Symbol symbol, std::function<void()> click)
	{
		auto button = ref new AppBarButton();
		button->Label = label;
		auto icon = ref new SymbolIcon();
		icon->Symbol = symbol;
		button->Icon = icon;
		button->Click += ref new RoutedEventHandler([click](Object^, RoutedEventArgs^)
		{
			click();
		});
		return button;
	}

	Brush^ D6Background(int which)
	{
		switch (which % 3)
		{
		case 0:
			return safe_cast<Brush^>(Application::Current->Resources->Lookup(L"PhoneBackgroundBrush"));
		case 1:
			return ref new SolidColorBrush(ColorHelper::FromArgb(0xFF, 0x80, 0x80, 0x80));
		default:
		{
			// A stand-in for a photo: Sup's accent into a warm yellow.
			auto picture = ref new LinearGradientBrush();
			picture->StartPoint = Point(0, 0);
			picture->EndPoint = Point(1, 1);
			auto from = ref new GradientStop();
			from->Color = ColorHelper::FromArgb(0xFF, 0x08, 0x64, 0x58);
			from->Offset = 0;
			auto to = ref new GradientStop();
			to->Color = ColorHelper::FromArgb(0xFF, 0xE0, 0xA0, 0x30);
			to->Offset = 1;
			picture->GradientStops->Append(from);
			picture->GradientStops->Append(to);
			return picture;
		}
		}
	}
}

DesignProbePage::DesignProbePage()
	: _d1Mode(1), _d1Events(0), _d2K(1), _d6Back(0), _frames(0), _attached(false)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	FillD1();
	D2KButton->Content = L"k = " + kD2Ks[_d2K].ToString();

	WeakReference weak(this);
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
		{
			self->Attach();
		}
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
		{
			self->Detach();
		}
	});
	Tabs->SelectionChanged += ref new SelectionChangedEventHandler([weak](Object^, SelectionChangedEventArgs^)
	{
		if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
		{
			self->ShowAppBar();
		}
	});
}

void DesignProbePage::Attach()
{
	if (_attached)
	{
		return;
	}
	_attached = true;
	WeakReference weak(this);
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		DesignProbePage^ self = weak.Resolve<DesignProbePage>();
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			self->Frame->GoBack();
		}
	});
	_renderToken = CompositionTarget::Rendering += ref new EventHandler<Object^>([weak](Object^, Object^)
	{
		if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
		{
			++self->_frames;
		}
	});
	_fpsTimer = ref new DispatcherTimer();
	_fpsTimer->Interval = Motion::Seconds(1);
	_fpsTimer->Tick += ref new EventHandler<Object^>([weak](Object^, Object^)
	{
		if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
		{
			self->FpsText->Text = L"frames/s: " + self->_frames.ToString();
			self->_frames = 0;
			self->ShowD1Info();
			self->_d1Events = 0;
		}
	});
	_fpsTimer->Start();
	_d1ChangedToken = D1Scroller->ViewChanged += ref new EventHandler<ScrollViewerViewChangedEventArgs^>(
		[weak](Object^, ScrollViewerViewChangedEventArgs^)
	{
		DesignProbePage^ self = weak.Resolve<DesignProbePage>();
		if (self != nullptr && self->_d1Mode == 1)
		{
			++self->_d1Events;
			self->MoveD1Photo(self->D1Scroller->VerticalOffset);
		}
	});
	_d1ChangingToken = D1Scroller->ViewChanging += ref new EventHandler<ScrollViewerViewChangingEventArgs^>(
		[weak](Object^, ScrollViewerViewChangingEventArgs^ e)
	{
		DesignProbePage^ self = weak.Resolve<DesignProbePage>();
		if (self != nullptr && self->_d1Mode == 2)
		{
			++self->_d1Events;
			self->MoveD1Photo(e->NextView->VerticalOffset);
		}
	});
	ShowD6();
	ShowAppBar();
}

void DesignProbePage::Detach()
{
	if (!_attached)
	{
		return;
	}
	_attached = false;
	HardwareButtons::BackPressed -= _backToken;
	CompositionTarget::Rendering -= _renderToken;
	_fpsTimer->Stop();
	_fpsTimer = nullptr;
	D1Scroller->ViewChanged -= _d1ChangedToken;
	D1Scroller->ViewChanging -= _d1ChangingToken;
	if (_d1Load != nullptr)
	{
		_d1Load->Stop();
		_d1Load = nullptr;
	}
}

void DesignProbePage::ShowAppBar()
{
	// One bar for good, its commands changed: a Page.BottomAppBar replaced
	// while the page comes on screen hides the app bar (MainPage.xaml.h).
	auto bar = dynamic_cast<CommandBar^>(BottomAppBar);
	if (bar == nullptr)
	{
		bar = ref new CommandBar();
		BottomAppBar = bar;
	}
	bar->PrimaryCommands->Clear();
	bar->ClosedDisplayMode = AppBarClosedDisplayMode::Compact;
	WeakReference weak(this);
	switch (Tabs->SelectedIndex)
	{
	case kD1:
		bar->PrimaryCommands->Append(MakeButton(L"mode", Symbol::Switch, [weak]()
		{
			if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
			{
				self->_d1Mode = (self->_d1Mode + 1) % 3;
				self->MoveD1Photo(self->D1Scroller->VerticalOffset);
				self->ShowD1Info();
			}
		}));
		bar->PrimaryCommands->Append(MakeButton(L"load", Symbol::Clock, [weak]()
		{
			DesignProbePage^ self = weak.Resolve<DesignProbePage>();
			if (self == nullptr)
			{
				return;
			}
			if (self->_d1Load != nullptr)
			{
				self->_d1Load->Stop();
				self->_d1Load = nullptr;
			}
			else
			{
				// The worst case for a UI-thread parallax: the thread busy half of
				// every frame, as a page loading pictures while it scrolls.
				self->_d1Load = ref new DispatcherTimer();
				self->_d1Load->Interval = Motion::Seconds(0.016);
				self->_d1Load->Tick += ref new EventHandler<Object^>([](Object^, Object^)
				{
					const ULONGLONG until = GetTickCount64() + 8;
					while (GetTickCount64() < until)
					{
					}
				});
				self->_d1Load->Start();
			}
			self->ShowD1Info();
		}));
		break;
	case kD6:
		bar->PrimaryCommands->Append(MakeButton(L"background", Symbol::Pictures, [weak]()
		{
			if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
			{
				++self->_d6Back;
				self->ShowD6();
			}
		}));
		break;
	default:
		break;
	}
}

void DesignProbePage::FillD1()
{
	auto mid = safe_cast<Brush^>(Application::Current->Resources->Lookup(L"PhoneMidBrush"));
	for (int i = 0; i < 60; ++i)
	{
		auto row = ref new StackPanel();
		row->Margin = Thickness(19.2, 9.6, 19.2, 0);
		auto caption = ref new TextBlock();
		caption->Text = L"caption " + i.ToString();
		caption->FontSize = 14.933;
		caption->Foreground = mid;
		auto value = ref new TextBlock();
		value->Text = L"+7 900 000-00-" + (i < 10 ? L"0" : L"") + i.ToString();
		value->FontSize = 18.14;
		row->Children->Append(caption);
		row->Children->Append(value);
		D1Rows->Children->Append(row);
	}
}

void DesignProbePage::MoveD1Photo(double offset)
{
	auto move = safe_cast<TranslateTransform^>(D1Photo->RenderTransform);
	if (_d1Mode == 0)
	{
		move->Y = 0;
		D1Photo->Opacity = 1;
		return;
	}
	// Past the photo's height it is gone under the rows: nothing to move.
	const double at = offset < 0 ? 0 : (offset > kD1Photo ? kD1Photo : offset);
	move->Y = at * 0.5;
	D1Photo->Opacity = 1 - 0.4 * at / kD1Photo;
}

void DesignProbePage::ShowD1Info()
{
	String^ load = _d1Load != nullptr ? L"\nunder load" : L"\nno load";
	D1Info->Text = ref new String(kD1Modes[_d1Mode]) + load + L"\nevents/s: " + _d1Events.ToString();
}

void DesignProbePage::OnD2K(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_d2K = (_d2K + 1) % 3;
	D2KButton->Content = L"k = " + kD2Ks[_d2K].ToString();
}

void DesignProbePage::OnD2Open(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Windows::UI::Xaml::Controls::Frame^ frame = Frame;
	Object^ k = kD2Ks[_d2K];
	Sup::App::Seamless([frame, k]() { frame->Navigate(DesignProbeSheetPage::typeid, k); });
}

void DesignProbePage::ShowD6()
{
	D6Back->Background = D6Background(_d6Back);
	// MRT's Scale, not ResolutionScale (C4973 on the phone): the shadow's PNG is .scale-240 only.
	String^ scale = Windows::ApplicationModel::Resources::Core::ResourceContext::GetForCurrentView()
		->QualifierValues->Lookup(L"Scale");
	D6Info->Text = L"raw pixels per DIP: " + DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel.ToString() +
		L"\nMRT scale: " + scale +
		L"\n1: NineGrid 22 px; 2: 51 px; 2 ÷2.4: 21.25";
}
