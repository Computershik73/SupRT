//
// AboutPage.xaml.cpp
//

#include "pch.h"
#include "Pages\AboutPage.xaml.h"
#include "App.xaml.h"
#include "Controls\Motion.h"
#include "Services\AppHost.h"

using namespace Sup::Pages;
using namespace Sup::Services;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Media::Animation;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	// The wizard's (SetupPage kEnterAt, kEnterSeconds): in at 60 % of the 0.8 s circle.
	const double kEnterAt = 0.48;
	const double kEnterSeconds = 0.25;
	const double kLeaveSeconds = 0.2;
	const double kSettleSeconds = 0.05;
	const int kSettleTicks = 16;  // 0.8 s at most, then opened where it is
}

AboutPage::AboutPage()
	: _opened(false), _closing(false), _ticks(0)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	PageTitle->LargeTitle = AppHost::Current().Localizer().GetLower(L"SupAbout");
	AuthorsHead->Text = AppHost::Current().Localizer().GetLower(L"SupAboutAuthors");  // heads as the main page's "chats"
	BuiltHead->Text = AppHost::Current().Localizer().GetLower(L"SupAboutBuiltWith");
	Windows::ApplicationModel::PackageVersion v = Windows::ApplicationModel::Package::Current->Id->Version;
	VersionText->Text = v.Major.ToString() + L"." + v.Minor.ToString() + L"." + v.Build.ToString() + L"." +
		v.Revision.ToString();
}

void AboutPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	Page::OnNavigatedTo(e);
	Backdrop->Source = App::TakeBackdrop();  // the main page as it was: the circle opens over it
	Backdrop->Margin = Thickness(0, App::BackdropTop() - Margin.Top, 0, 0);  // Margin: Controls/BarRoom's
	WeakReference weak(this);
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		AboutPage^ self = weak.Resolve<AboutPage>();
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			self->Close();
		}
	});
	// The circle needs the page where it stays: from Loaded, until two ticks agree.
	_loadedToken = Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		AboutPage^ self = weak.Resolve<AboutPage>();
		if (self == nullptr || self->_settle != nullptr)
		{
			return;
		}
		self->_place = self->Place();
		self->_settle = ref new DispatcherTimer();
		self->_settle->Interval = Controls::Motion::Seconds(kSettleSeconds);
		self->_settle->Tick += ref new EventHandler<Object^>([weak](Object^, Object^)
		{
			if (AboutPage^ page = weak.Resolve<AboutPage>())
			{
				page->OnSettleTick();
			}
		});
		self->_settle->Start();
	});
}

void AboutPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	Page::OnNavigatedFrom(e);
	HardwareButtons::BackPressed -= _backToken;
	Loaded -= _loadedToken;
	if (_settle != nullptr)
	{
		_settle->Stop();
	}
}

Rect AboutPage::Place()
{
	const Point at = Root->TransformToVisual(nullptr)->TransformPoint(Point(0, 0));
	return Rect(at.X, at.Y, float(Root->ActualWidth), float(Root->ActualHeight));
}

void AboutPage::OnSettleTick()
{
	const Rect now = Place();
	const bool still = now.X == _place.X && now.Y == _place.Y && now.Width == _place.Width && now.Height == _place.Height;
	_place = now;
	if ((still && now.Height > 0) || ++_ticks >= kSettleTicks)
	{
		Backdrop->Margin = Thickness(0, App::BackdropTop() - now.Y, 0, 0);  // where it stands for good
		_settle->Stop();
		Open();
	}
}

Point AboutPage::Center()
{
	return Point(float(Root->ActualWidth / 2), float(Root->ActualHeight / 2));
}

void AboutPage::Open()
{
	if (_opened)
	{
		return;
	}
	_opened = true;
	Noise->Reveal(Center(), nullptr);
	auto board = ref new Storyboard();
	Controls::Motion::AddFade(board, Content, 0, 1, kEnterAt, kEnterSeconds);
	board->Completed += ref new EventHandler<Object^>([](Object^ sender, Object^)
	{
		safe_cast<Storyboard^>(sender)->Stop();
	});
	Content->Opacity = 1;
	board->Begin();
}

void AboutPage::Close()
{
	if (_closing || !_opened)
	{
		return;
	}
	_closing = true;
	Content->IsHitTestVisible = false;
	auto board = ref new Storyboard();
	Controls::Motion::AddFade(board, Content, 1, 0, 0, kLeaveSeconds);
	board->Begin();
	Noise->Conceal(Center(), []()
	{
		App::GoBackQuietly();  // the page under the picture: no step to the eye
	});
}
