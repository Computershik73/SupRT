//
// InAppBanner.xaml.h
// A message in another chat while the app is open - WhatsApp 2.16's
// InAppToast with its InAppNotificationPanel: one line on the accent at the
// top, "Name: text" ("Name @ Group: text" in a group, 📷 🎥 📄 📍 before a
// caption, a file's name or a place - NotificationString.GetForMessage),
// gone after 5 s, swiped away to either side or up (modern Metro §6.9: the
// drag's first move picks the way; a flick, or let go past a third of the
// width - of the height upwards; short of it it comes back), a tap opens the
// chat over the main page. A new
// one replaces the one shown; leaving the app (suspension) takes it away.
//
// When (App's new-message alert): someone's new message in a chat not muted
// (ChatListModel::Incoming), the window active, and neither the main page
// (2.16 skipped the chat list; Sup's main page shows the chats on its first
// tab, so all of it) nor that chat on screen.
//
// Against 2.16: it sits under the status bar rather than over it (at the
// visible bounds' top, less the popup's own measured origin) - 2.16 hid
// the system tray for it, and on WinRT hiding the status bar resizes the
// page under it (the visible bounds grow), so every screen would jump. Its
// line is made from the chat list's row (sender, title, preview) rather than
// from PushResources' sentences, which the app does not carry.
//
// The same banner, staying, leads back to a running call whose screen was
// left by Back (2.18; UpdateCall): "tap to return to call".
//
// A Popup on the window, not in a page: it outlives navigation. Watch is
// called once, by App, with the app's frame. UI thread only.
//

#pragma once

#include "Views\InAppBanner.g.h"

namespace Sup
{
	namespace Views
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class InAppBanner sealed
		{
		public:
			InAppBanner();

		internal:
			static void Watch(Windows::UI::Xaml::Controls::Frame^ frame);
			// The banner shown, if any, gone at once: the app is being suspended -
			// its timers and storyboards stop there, and a banner kept across it
			// once stayed on screen for good (seen on the emulator, not repeated).
			static void Dismiss();
			// A call runs and its screen is not up (left by Back, 2.18): a banner
			// that stays - no timeout, no swipe - and a tap brings the call screen
			// back. Shown by a navigation or the screen's layer going (a call just
			// begun has its screen coming); taken away by one, the screen coming,
			// or the call's end.
			static void UpdateCall(bool navigated);

		private:
			static void OnIncoming(ViewModels::ChatItem^ chat);

			void Open(Platform::String^ jid, Platform::String^ line);
			void Close();
			enum Board { Appear, TimeoutDismiss, UserDismiss, UserRestore, kBoardCount };
			void Play(Board which, std::function<void()> done);
			void TimedOut();
			void DragEnded(double velocity);
			double Share();  // how far the drag took it: of the width, or of the height upwards
			int _axis;       // the drag's way: 0 not yet, 1 sideways, 2 up
			void OnDragStarted(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationStartedRoutedEventArgs^ e);
			void OnDragDelta(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationDeltaRoutedEventArgs^ e);
			void OnDragCompleted(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationCompletedRoutedEventArgs^ e);
			void OnTapped(Platform::Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e);

			Platform::String^ _jid;
			Windows::UI::Xaml::Controls::Primitives::Popup^ _popup;
			Windows::UI::Xaml::DispatcherTimer^ _timeout;  // 5 s on screen (InAppToast.timeoutInSeconds)
			Windows::UI::Xaml::DispatcherTimer^ _dragLost;  // 2.5 s without a move ends a drag
			Windows::UI::Xaml::Media::Animation::Storyboard^ _boards[kBoardCount];
			int _playing;  // a Board; -1 none
			std::function<void()> _done;  // when _playing completes
			bool _tapped;
		};
	}
}
