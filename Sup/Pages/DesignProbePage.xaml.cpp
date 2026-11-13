//
// DesignProbePage.xaml.cpp
//

#include "pch.h"
#include "Pages\DesignProbePage.xaml.h"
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
	: _d6Back(0), _frames(0), _attached(false)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;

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
		}
	});
	_fpsTimer->Start();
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
