//
// BackgroundPage.xaml.cpp
//

#include "pch.h"
#include "Pages\BackgroundPage.xaml.h"
#include "Services\AppHost.h"
#include "Controls\Overlay.h"
#include "Controls\BarRoom.h"

using namespace Sup::Pages;
using namespace Sup::Services;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Navigation;

BackgroundPage::BackgroundPage()
	: _attached(false)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	PageTitle->LargeTitle = AppHost::Current().Localizer().GetLower(L"SupBgInstallHeader");

	WeakReference weak(this);
	SizeChanged += ref new SizeChangedEventHandler([weak](Object^, SizeChangedEventArgs^)
	{
		// The buttons at the foot above the hidden navigation bar's strip, where they
		// would be clicked but never pressed (BarRoom::HiddenNav); 9.6 as in XAML.
		if (BackgroundPage^ self = weak.Resolve<BackgroundPage>())
		{
			self->Setup->Margin = Thickness(0, 0, 0, 9.6 + Sup::Controls::BarRoom::HiddenNav());
		}
	});
	Setup->Finished += ref new EventHandler<bool>([weak](Object^, bool)
	{
		BackgroundPage^ self = weak.Resolve<BackgroundPage>();
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			self->Frame->GoBack();
		}
	});
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		BackgroundPage^ self = weak.Resolve<BackgroundPage>();
		if (self == nullptr || self->_attached)
		{
			return;
		}
		self->_attached = true;
		self->_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
		{
			if (Sup::Controls::Overlay::Any())
			{
				return;  // a layer is up (Controls/Overlay): its Back
			}
			if (BackgroundPage^ page = weak.Resolve<BackgroundPage>())
			{
				args->Handled = true;
				page->Setup->Leave();  // Finished goes back, once rolled back
			}
		});
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		BackgroundPage^ self = weak.Resolve<BackgroundPage>();
		if (self != nullptr && self->_attached)
		{
			self->_attached = false;
			HardwareButtons::BackPressed -= self->_backToken;
		}
	});
}

void BackgroundPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	if (e->NavigationMode != NavigationMode::New)
	{
		return;  // only the first arrival starts it
	}
	auto install = dynamic_cast<IBox<bool>^>(e->Parameter);
	Setup->Begin(install == nullptr || install->Value);
}
