//
// ChatInfoPage.xaml.h
// A person's or a group's info (design U4 §4.2, §4.3): WhatsApp 2.16's
// ContactInfoPage and GroupInfoPage as one page - they share their frame (the
// name in the small title, the pivot "profile" or "info" / "media", the
// picture with its zoom, ChatInfoTabHeader, the media tab) and differ in the
// middle: a person's number with "message" and their status; a group's
// subject, description, "participants N of 1024", the participants (2.16's
// menu on a tap: message them, their info), "created ...", and the
// read-only band when we are no longer in it. The divergence from the design
// (two pages) saves a copy of that frame.
//
// The parameter is the JID. Its own InfoModel (two info pages may be on the
// stack: a group, then one of its members), opened in OnNavigatedTo, closed in
// OnNavigatedFrom. Not cached. Left for later (design §4.2): the address
// book's footer and invitations, and the full-screen viewer (a photo or a
// video of the media tab opens in the phone's app meanwhile).
//
// UI thread only.
//

#pragma once

#include <memory>
#include <string>

#include "Pages\ChatInfoPage.g.h"
#include "ViewModels\InfoModel.h"
#include "Views\ChatInfoTabHeader.xaml.h"
#include "Views\MediaTabView.xaml.h"
#include "Views\ProfilePhoto.xaml.h"

namespace Sup
{
	namespace Pages
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class ChatInfoPage sealed
		{
		public:
			ChatInfoPage();

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;
			virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			void Show();
			void ShowTexts();
			void OnMessageClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnMemberClick(Platform::Object^ sender, Windows::UI::Xaml::Controls::ItemClickEventArgs^ e);

			std::unique_ptr<ViewModels::InfoModel> _model;
			std::string _jid;
			int _subscription;
			int _languageSubscription;
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
