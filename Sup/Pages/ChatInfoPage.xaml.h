//
// ChatInfoPage.xaml.h
// A person's or a group's info (modern Metro spec §6.4, the mock-up's "info";
// before it design U4 §4.2, §4.3): one page for both - they share the hero,
// the row of actions and most fields. Under the picture four rings: message,
// call, video, mute (a group: message and mute; mute filled while on, its
// menu of how long the chat list's - protocol 20). Then fields, label over
// value (Controls/InfoField): a person's number and about, a group's
// description; the last four media as a strip (Views/MediaStrip; the label
// opens Pages/MediaListPage, a square the viewer); groups in common; our
// calls with them; the address book's rows (Services/BookFooter);
// encryption, explained on a tap. A group's participants are the list's
// items (2.16's menu on a tap: message them, their info), "created ..." its
// footer, and the read-only band when we are no longer in it.
//
// The bar is the mock-up's: edit, share, search. A person: edit is their name
// in our WhatsApp (protocol 22, EditContact - the phone's address book is not
// Sup's to change), share their card (Services/CardSharing). A group we are in
// can be changed (protocol 16, GroupAction): "add participant" is its first
// row (the recipient picker), edit its subject, leave it from the bar's menu;
// an admin's participant menu also makes or dismisses admins and removes. A
// failure says 2.16's words for it; success shows by the rows' Changed. Search
// opens the chat with its search (ChatPage::OpenOnSearch). Our calls with a
// person: the newest as a field, the rest unrolled in place on a tap
// (Motion::Roll).
//
// The modern Metro mock-up's (M4): the picture across the page at its shape
// (0.704 of the width) - the full one the core fetched, decoded at that width
// - with the name in Light 40 and the number or the group's count over a shade
// from 40 % of its height down. No pivot any more: one ListView is the page,
// its header the hero and all under it, its items a group's participants;
// all of a chat's media is Pages/MediaListPage. Scrolling leaves the picture
// behind at half the scroll and darkens it (probe D1: from ViewChanging), the
// holder HeroParallax moving it so the flight keeps its own transform; the
// picture is clipped to the hero but in flight. Opened from the chat's header
// (Morph armed by ChatPage) it comes by a flight, not the frame's slide: the
// header's picture and name leave the chat page (its picture, App::Seamless,
// has them patched over with the page's black) and fly to their places in the
// hero, growing on the
// way, the rest fades in; Back flies the same way home. No bar in flight:
// the chat's goes as the page comes, ours (a group's) shows once the flight
// is over and goes before the flight back. Bars resize no page (Controls/
// BarRoom); before that a look-alike of the chat's bar stood in through the
// flight, and the bar still showed up on this page in flight. The page's first
// frame is the chat page's picture with the two standing where they stood,
// and the flight begins only when the page's arrival is done.
//
// Once the hero has scrolled up to its name, its foot - the name and the line
// under it over their part of the picture - stays at the page's top and the
// list goes on under it (ShowPinned). The actions are tiles (WaTileButtonStyle),
// the media three squares and a ring for all of it; under a person's name who
// is online as the chat's header said, else "offline" - the number is a field.
//
// The name is one line: a longer one runs to and fro across the page (a
// marquee on the name's TranslateX, the flight's own transform - so it runs
// only while no flight does, and stops before one).
//
// After the phone (2026-11-15): the hero takes the picture's own shape
// (FitHero); the actions are rings in the app bar button's proportions with
// its label, one gap apart and from the edges for as many as show
// (LayActions); the heads are the main page's tabs' (Controls/InfoField), the
// media's with a ring that opens all of it instead of being a button itself;
// our calls are the calls tab's rows, three and the rest unrolled; a
// participant's row has their picture and its corner texts in the top right;
// "add participant" is the wizard's FlowButton; the bar's room is taken once
// the bar shows (Controls/BarRoom::Refit) - the list's end lay under it.
//
// The parameter is the JID. Its own InfoModel (two info pages may be on the
// stack: a group, then one of its members), opened in OnNavigatedTo, closed in
// OnNavigatedFrom. Kept by the frame only while a page opened from it shows
// (OnNavigatingFrom, Forget), so OnNavigatedTo may come to the same page
// again. Left out (design U4 §4.2): invitations.
//
// UI thread only.
//

#pragma once

#include <memory>
#include <string>

#include "Pages\ChatInfoPage.g.h"
#include "ViewModels\InfoModel.h"
#include "Views\MediaStrip.xaml.h"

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
			// Before navigating to an info page anew: the one the frame may still
			// keep (see OnNavigatingFrom) goes, or the frame hands it out again.
			static void Forget();

		protected:
			virtual void OnNavigatingFrom(Windows::UI::Xaml::Navigation::NavigatingCancelEventArgs^ e) override;
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;
			virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			void Show();
			void ShowTexts();
			void OnMessageClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnCallClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnVideoClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnMuteClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			bool Muted() const;
			void ShowMute();  // the ring filled while muted
			void OnMemberClick(Platform::Object^ sender, Windows::UI::Xaml::Controls::ItemClickEventArgs^ e);
			void ShowBar();
			void ShowMediaLabel();  // "media N" over the strip
			void LayActions();      // the rings one gap apart, and from the edges
			void FitHero();         // the hero in the picture's shape
			void SetMembers(Windows::Foundation::Collections::IVector<Platform::Object^>^ items);
			void OnMediaClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			static void ExplainEncryption(bool group);
			void ShowCallLog();
			void OnCallsClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnAddMemberClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void EditSubject();
			void EditName();     // a person's, in our WhatsApp (protocol 22)
			void ConfirmLeave();   // a person's: our last calls with them, under their info
			void ShowHero();
			void MeasureFlight();
			void Pose(bool header);
			void PlayMorph(bool back);
			void ShowPinned();      // the hero's foot kept at the page's top
			double PinnedHeight();
			void MoveHero(double offset);  // the parallax and the fold, at the list's offset
			void ClipHero();               // the picture inside the hero, but in flight
			void OnListLoaded(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnListSizeChanged(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
			void FitName();       // the rail as high as the name's one line
			void StartMarquee();  // when the name is wider than the page; again with a new name or width
			void StopMarquee();   // the name back at its place, unclipped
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
			bool _folded;           // the hero is scrolled up to its foot: the kept copy shows
			Windows::UI::Xaml::Controls::ScrollViewer^ _scroller;  // the list's, once loaded
			Windows::Foundation::EventRegistrationToken _changingToken;
			double _nameScale;      // the chat header's name to the hero's
			bool _flies;            // MeasureFlight found both ends
			double _photoScale, _photoX, _photoY, _nameX, _nameY;  // the header's end of the flight (MeasureFlight)
			Windows::Foundation::Rect _from, _fromTitle;  // the chat header's picture and title, in the window
			Windows::UI::Xaml::Media::Animation::Storyboard^ _marquee;  // while the name runs
			Platform::String^ _marqueeText;  // the name and the room it runs for
			double _marqueeRoom;
			int _subscription;
			int _languageSubscription;
			int _chatsSubscription;  // the chat's row: its mute
			bool _callsRolling;      // the calls unroll or roll up
			bool _barMember;         // the bar was made for a group we are in
			bool _arrived;           // the flight in was played (Loaded comes again to a kept page)
			bool _visited;           // OnNavigatedTo ran before
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
