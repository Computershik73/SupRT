//
// NewGroupPage.xaml.h
// A new group (UI spec §5.8, 2.16's GroupCreationPage and its participant
// picker on one page): the subject and the WhatsApp contacts ticked in the
// phone's multiple-selection list. "Create" sends CreateGroup (protocol 16)
// and waits - the core answers once WhatsApp made it - then opens the new
// group's chat (App::ShowChat, the main page under it); a failure says
// 2.16's GroupCreateFail and keeps the page as it was. 2.16's group icon
// on creation is left out: the icon is the info page's later.
//
// Modern Metro (§6.9): one flow on one page. Step 1, the people: the phone's
// check boxes, those ticked gathered on top as small square pictures (a tap
// takes one off), "next" once there is one. Step 2, the group: its tile (the
// default picture - see above) and the subject over the people picked;
// "create" once there is a subject; Back returns to step 1 with the ticks kept.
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
			void UpdateCreate();
			void ShowStrip();
			void Step(bool naming);

			bool _busy;
			bool _naming;  // step 2
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
