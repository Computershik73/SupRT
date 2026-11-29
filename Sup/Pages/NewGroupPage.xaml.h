//
// NewGroupPage.xaml.h
// A new group (UI spec §5.8, 2.16's GroupCreationPage and its participant
// picker; modern Metro §6.9 and the user's rulings of 2026-11-29). "Create"
// sends CreateGroup (protocol 16) and waits - the core answers once WhatsApp
// made it - then opens the new group's chat (App::ShowChat, the main page
// under it); a failure says 2.16's GroupCreateFail and keeps the page as it
// was. 2.16's group icon on creation is left out: the icon is the info
// page's later.
//
// One flow on one page, titled as the main page's pivot header:
//  Step 1, the people: under the head "selected" those ticked, as the main
//    page's pinned tiles (three a row, no "+" after them; a tap takes one
//    off), under "people" WhatsApp's people in letter groups as the main
//    page's people tab, with the phone's check boxes - never ourselves.
//    "Next" once there is one.
//  Step 2, the group: the head "subject" over its box, "participants" over
//    the same tiles of those picked; "create" once there is a subject. Back
//    returns to step 1 with the ticks kept.
// The steps change as the setup wizard's (SetupPage::Leave / Enter): the old
// one slides 40 away and fades in 0.12 s, then the new one comes 60 in from
// the side it comes from and fades in over 0.35 s.
//
// Not cached. UI thread only.
//

#pragma once

#include "Pages\NewGroupPage.g.h"

namespace Sup
{
	namespace Pages
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class NewGroupPage sealed
		{
		public:
			NewGroupPage();

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;
			virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			void OnChanged(Platform::Object^ sender, Windows::UI::Xaml::Controls::TextChangedEventArgs^ e);
			void OnSelectionChanged(Platform::Object^ sender, Windows::UI::Xaml::Controls::SelectionChangedEventArgs^ e);
			void OnCreateClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnNextClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnTileClick(Platform::Object^ sender, Windows::UI::Xaml::Controls::ItemClickEventArgs^ e);
			void OnTilesSized(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
			void UpdateCreate();
			void ShowPicked();
			void Step(bool naming);
			void Leave(Windows::UI::Xaml::FrameworkElement^ from, Windows::UI::Xaml::FrameworkElement^ to, int direction);

			bool _busy;
			bool _naming;  // step 2
			bool _moving;  // a step change under way: taps wait it out
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
