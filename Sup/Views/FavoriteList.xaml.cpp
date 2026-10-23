//
// FavoriteList.xaml.cpp
//

#include "pch.h"
#include "Views\FavoriteList.xaml.h"
#include "Services\AppHost.h"
#include "ViewModels\ContactGroups.h"
#include "Views\JumpGrid.h"

using namespace Sup::Views;
using namespace Sup::Services;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Data;

namespace
{
	// FavoriteList.cs: fewer people than this - one flat list.
	const unsigned kFlatBelow = 30;

	Windows::UI::Xaml::Visibility Shown(bool shown)
	{
		return shown ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	}
}

FavoriteList::FavoriteList()
	: _subscription(0), _languageSubscription(0)
{
	InitializeComponent();
	JumpGrid::Fit(Letters);
	WeakReference weak(this);
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		FavoriteList^ self = weak.Resolve<FavoriteList>();
		if (self == nullptr || self->_subscription != 0)
		{
			return;
		}
		auto show = [weak]()
		{
			if (FavoriteList^ list = weak.Resolve<FavoriteList>())
			{
				list->Show();
			}
		};
		self->_subscription = AppHost::Current().Contacts().Subscribe(show);
		self->_languageSubscription = AppHost::Current().Localizer().Subscribe(show);
		self->Show();
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (FavoriteList^ self = weak.Resolve<FavoriteList>())
		{
			AppHost::Current().Contacts().Unsubscribe(self->_subscription);
			AppHost::Current().Localizer().Unsubscribe(self->_languageSubscription);
			self->_subscription = self->_languageSubscription = 0;
		}
	});
}

bool FavoriteList::HandleBack()
{
	if (Zoom->Visibility == Windows::UI::Xaml::Visibility::Visible && !Zoom->IsZoomedInViewActive)
	{
		Zoom->ToggleActiveView();
		return true;
	}
	return false;
}

void FavoriteList::Show()
{
	AppHost &host = AppHost::Current();
	ContactListModel &contacts = host.Contacts();
	const bool loaded = contacts.IsLoaded();
	Loading->Visibility = Shown(!loaded);
	if (!loaded)
	{
		Flat->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
		Zoom->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
		return;
	}
	Localizer &loc = host.Localizer();
	auto people = contacts.Items();
	String^ count = loc.GetPlural(L"NumOfFavsPlural", people->Size);
	String^ invite = loc.Get(L"InviteFriendsToWA");
	const bool flat = people->Size < kFlatBelow;
	Flat->Visibility = Shown(flat);
	Zoom->Visibility = Shown(!flat);
	if (flat)
	{
		Flat->ItemsSource = people;
		FlatCount->Text = count;
		FlatInvite->Content = invite;
		return;
	}
	auto source = safe_cast<CollectionViewSource^>(Resources->Lookup(L"Groups"));
	source->Source = ContactGroups::Group(people, [](Object^ item)
	{
		return safe_cast<ContactItem^>(item)->Name;
	});
	Letters->ItemsSource = source->View->CollectionGroups;
	GroupedCount->Text = count;
	GroupedInvite->Content = invite;
}
