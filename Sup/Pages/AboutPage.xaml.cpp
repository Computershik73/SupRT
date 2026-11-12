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
	const double kEnterSeconds = 0.5;
	const double kEnterShift = 48;
	const double kLeaveSeconds = 0.2;
}

AboutPage::AboutPage()
	: _opened(false), _closing(false)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	PageTitle->LargeTitle = AppHost::Current().Localizer().GetLower(L"SupAbout");
	Windows::ApplicationModel::PackageVersion v = Windows::ApplicationModel::Package::Current->Id->Version;
	VersionText->Text = v.Major.ToString() + L"." + v.Minor.ToString() + L"." + v.Build.ToString() + L"." +
		v.Revision.ToString();
}

void AboutPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	Page::OnNavigatedTo(e);
	Backdrop->Source = App::TakeBackdrop();  // the main page as it was: the circle opens over it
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
	// The circle needs the page's size: after the first layout.
	_loadedToken = Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (AboutPage^ self = weak.Resolve<AboutPage>())
		{
			self->Open();
		}
	});
}

void AboutPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	Page::OnNavigatedFrom(e);
	HardwareButtons::BackPressed -= _backToken;
	Loaded -= _loadedToken;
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
	Controls::Motion::AddFade(board, Content, 0, 1, kEnterAt, kEnterSeconds / 2);
	Controls::Motion::AddSlide(board, Content->RenderTransform, L"X", kEnterShift, 0, kEnterAt, kEnterSeconds);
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
