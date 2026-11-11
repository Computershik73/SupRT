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
// A group we are in can be changed (protocol 16, GroupAction): the bar adds a
// participant (the recipient picker), edits the subject, exits the group;
// an admin's participant menu also makes or dismisses admins and removes. A
// failure says 2.16's words for it; success shows by the rows' Changed.
//
// Its top is the call screen's (2026-11-11): the picture square across the
// page - the full one the core fetched, decoded at that width - with the name
// and the number or the group's count on it. Opened from the chat's header
// (Morph armed by ChatPage) it comes by a flight, not the frame's slide: the
// The hero scrolls away with the profile; once it is under the top, a compact
// bar - the chat page's header in small: picture, name, who is online - stands
// in for it (always on the media tab). There are no tab headers: "media" is a
// line of the profile, and a swipe.
//
// header's picture grows into it, the name moves and grows, the rest fades in,
// over a picture of the chat page (App::Seamless: no frame turnstile); Back
// flies the same way home.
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

namespace Sup
{
	namespace Pages
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class ChatInfoPage sealed
		{
		public:
			ChatInfoPage();

		internal:
			// The next ChatInfoPage flies in from these (ChatPage's header): call
			// right before navigating.
			static void Morph(Windows::UI::Xaml::FrameworkElement^ picture, Windows::UI::Xaml::FrameworkElement^ title,
				Windows::UI::Xaml::Media::ImageSource^ image, Platform::String^ subtitle);

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;
			virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			void Show();
			void ShowTexts();
			void OnMessageClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnMemberClick(Platform::Object^ sender, Windows::UI::Xaml::Controls::ItemClickEventArgs^ e);
			void ShowBar();
			void ShowHero();
			void PlayMorph(bool back);
			void ShowCompact();
			void OnMembersLoaded(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnTabChanged(Platform::Object^ sender, Windows::UI::Xaml::Controls::SelectionChangedEventArgs^ e);
			void OnMediaClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnRootSizeChanged(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
			bool WeAreAdmin() const;
			// GroupAction for this group; failKey: 2.16's string when it fails ({0}: name).
			void Act(int action, const std::string &value, const std::string &member, Platform::String^ failKey,
				Platform::String^ name);

			std::unique_ptr<ViewModels::InfoModel> _model;
			std::string _jid;
			std::string _heroPath;  // the picture shown in the hero
			bool _morphing;         // flying: the hero keeps the header's picture
			bool _morphed;          // came by the flight: Back flies back
			Platform::String^ _presence;  // the chat header's online line, for the compact bar
			Windows::Foundation::Collections::IVector<Platform::Object^>^ _heldItems;  // participants, after the flight
			Windows::UI::Xaml::Controls::ScrollViewer^ _scroller;  // the profile list's
			Windows::Foundation::Rect _from, _fromTitle;  // the chat header's picture and title, in the window
			int _subscription;
			int _languageSubscription;
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
