//
// AboutPage.xaml.cpp
//

#include "pch.h"
#include "Pages\AboutPage.xaml.h"
#include "Controls\Motion.h"
#include "Controls\Overlay.h"
#include "Services\AppHost.h"

using namespace Sup::Pages;
using namespace Sup::Services;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Media::Animation;

namespace
{
	// The wizard's (SetupPage kEnterAt, kEnterSeconds): in at 60 % of the 0.8 s circle.
	const double kEnterAt = 0.48;
	const double kEnterSeconds = 0.25;
	const double kLeaveSeconds = 0.2;
}

AboutPage::AboutPage()
	: _opened(false), _closing(false)
{
	InitializeComponent();
	PageTitle->LargeTitle = AppHost::Current().Localizer().GetLower(L"SupAbout");
	AuthorsHead->Text = AppHost::Current().Localizer().GetLower(L"SupAboutAuthors");  // heads as the main page's "chats"
	BuiltHead->Text = AppHost::Current().Localizer().GetLower(L"SupAboutBuiltWith");
	Windows::ApplicationModel::PackageVersion v = Windows::ApplicationModel::Package::Current->Id->Version;
	VersionText->Text = v.Major.ToString() + L"." + v.Minor.ToString() + L"." + v.Build.ToString() + L"." +
		v.Revision.ToString();
}

void AboutPage::Show()
{
	auto page = ref new AboutPage();
	WeakReference weak(page);
	page->_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		AboutPage^ self = weak.Resolve<AboutPage>();
		if (self != nullptr && Controls::Overlay::Top() == self)
		{
			args->Handled = true;
			self->Close();
		}
	});
	page->Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (AboutPage^ self = weak.Resolve<AboutPage>())
		{
			self->Open();
		}
	});
	const EventRegistrationToken token = page->_backToken;
	Controls::Overlay::Push(page, [token]()
	{
		HardwareButtons::BackPressed -= token;
	});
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
	Noise->Reveal(Center(), []()
	{
		Controls::Overlay::Cover(true);  // the circle fills the screen: the page under is not drawn
	});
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
	Controls::Overlay::Cover(false);
	Content->IsHitTestVisible = false;
	auto board = ref new Storyboard();
	Controls::Motion::AddFade(board, Content, 1, 0, 0, kLeaveSeconds);
	board->Begin();
	WeakReference weak(this);
	Noise->Conceal(Center(), [weak]()
	{
		if (AboutPage^ self = weak.Resolve<AboutPage>())
		{
			Controls::Overlay::Remove(self);
		}
	});
}
