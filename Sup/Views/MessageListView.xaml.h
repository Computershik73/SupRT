//
// MessageListView.xaml.h
// The chat's inverted message list (spec UI §6.1) over the app's one
// MessageModel. What the inversion asks of it:
// - Its panel is a StackPanel (MessageListView.xaml says why), which keeps the
//   scroll offset: at the bottom (offset ~0) a new message shows at once; away
//   from it the list is scrolled on by what the head grew (OnPanelSized), so
//   what is read does not move - ItemsStackPanel's ItemsUpdatingScrollMode did
//   both, switched by hand. A row is set upright and moved in as its container
//   comes (ContainerContentChanging) or, should a plain panel not raise that,
//   as its bubble gets its template (MessageBubble::Made) - whichever is first.
// - Older messages load at the far end (offset near ScrollableHeight) - and
//   right after a change is drawn, while that end is near: the model's first
//   page is short, so the chat shows soon (MessageModel kFirstRows).
// - A hold: the platform's Holding and HoldGesture both listen on the list;
//   the first to fire gets Held the item and its bubble, the other is
//   dropped. The probe S1 saw no Holding under the flip, but its emulator
//   passed a press on only with the release (2026-10-24: press and release
//   came in the same millisecond, on any element) - which is right on a
//   phone is not known yet; one of the two is.
// - A quote's tap scrolls to the quoted message (MessageBubble::QuoteTapped,
//   set while the list is loaded); a bubble swiped right is a reply
//   (MessageBubble::Swiped, likewise).
// - Selecting (ChatPage's "select messages"): the list's own Multiple mode,
//   the phone's check boxes; holds are not heard meanwhile.
// - Modern Metro (spec M §6.3): a message that comes while the list is at its
//   bottom moves in as its container first shows - ours up from the input
//   line in 250 ms, someone else's 64 up in 350 ms (the artifact's "rise",
//   40 px); away from the bottom nothing moves and NewBelow counts them for
//   the page's "down" button, shown farther than a screen from the bottom.
//   "typing..." stands under the newest message (SetTyping).
// - The day of the topmost message in sight stays over the list's top
//   (ShowDay, on every ViewChanged): the band shows while that message's row
//   begins above the top, and the next day's own title pushes it up and out as
//   it comes. The panel's LastVisibleIndex lags behind a scroll, so the row
//   is looked for from it, and a row not made yet leaves the band as it is:
//   hidden for those frames, it let the messages blink through.
// - "Down" jumps to the bottom and the list slides up into place, 300 ms:
//   ChangeView's own animation went through rows whose heights the panel only
//   guesses, and they shifted about all the way down (the phone, 2026-11-14).
// - A day's title - the band or one over a day's first message - tapped is
//   the page's day picker (DayTapped); a day picked comes to the top with
//   its title (RevealAtTop: ScrollIntoView has no "bottom" for a flipped list),
//   and the band is shown again once the jump is laid out.
// - Every row is made, but only those within a few screens of what is shown
//   hold their pictures decoded (TellNearby -> MessageBubble::SetNearby).
// UI thread only; heard from Loaded to Unloaded.
//

#pragma once

#include <functional>

#include "Views\MessageListView.g.h"
#include "Controls\HoldGesture.h"
#include "ViewModels\MessageItem.h"

namespace Sup
{
	namespace Views
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class MessageListView sealed
		{
		public:
			MessageListView();

		internal:
			// A bubble held: its item and the element to show a menu at.
			std::function<void(ViewModels::MessageItem^ item, Windows::UI::Xaml::FrameworkElement^ bubble)> Held;
			// A bubble swiped right: its item, to answer.
			std::function<void(ViewModels::MessageItem^ item)> Swiped;
			// The newest message to the bottom (after sending).
			void ScrollToBottom();
			// The item in sight, its bubble lit 1.5 s (a message found elsewhere:
			// the media tab's audio).
			void Reveal(ViewModels::MessageItem^ item);
			// The list's item container's bubble for an item, or nullptr.
			Windows::UI::Xaml::FrameworkElement^ BubbleOf(ViewModels::MessageItem^ item);
			// Messages selected with check boxes (on) or not (off: the selection goes).
			void SetSelecting(bool on);
			bool IsSelecting() const { return _selecting; }
			// The selected messages, oldest first, without the "unread" divider.
			std::vector<ViewModels::MessageItem^> Selected();
			// The selection changed.
			std::function<void()> SelectionChanged;
			// Farther than a screen from the bottom, and what came meanwhile.
			bool IsFar() const { return _far; }
			int NewBelow() const { return _newBelow; }
			// Either of them changed.
			std::function<void()> DownChanged;
			// "typing..." under the newest message; nullptr: nobody.
			void SetTyping(Platform::String^ text);
			// A day's title was tapped - the band over the top or one over its
			// first message: a message's time of that day (ms), for the day picker.
			std::function<void(int64_t tsMs)> DayTapped;
			// The item at the top of the screen, its day's title in sight (the day
			// picker): Reveal's scroll, then the row's top set to the list's.
			void RevealAtTop(ViewModels::MessageItem^ item);

		private:
			void Attach();
			void Detach();
			void OnChanging(Windows::UI::Xaml::Controls::ListViewBase^ sender,
				Windows::UI::Xaml::Controls::ContainerContentChangingEventArgs^ args);
			// A row came: upright under the list's flip, and moved in if it just arrived.
			void OnRow(Windows::UI::Xaml::Controls::Primitives::SelectorItem^ container, ViewModels::MessageItem^ item,
				Windows::UI::Xaml::UIElement^ bubble);
			void OnPanelSized(double was, double now);
			void OnViewChanged();
			void OnHeld(Windows::UI::Xaml::UIElement^ source);
			void ShowLoading();
			void OnArrived(ViewModels::MessageItem^ item);
			void ShowDay();
			void SetBand(bool shown);
			void OnDayBandTapped(Platform::Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e);
			void LoadOlderIfNear();
			// Tells each row whether it is within a few screens of what is shown
			// (MessageBubble::SetNearby); unless forced, only after half a screen's scroll.
			void TellNearby(bool force);
			void SetFar(bool away, int newBelow);

			Windows::UI::Xaml::Controls::ScrollViewer^ _scroller;
			Windows::Foundation::EventRegistrationToken _viewToken;
			Windows::UI::Xaml::FrameworkElement^ _panel;  // the rows' StackPanel
			Windows::Foundation::EventRegistrationToken _panelToken;
			bool _headGrew;     // a message came at the head while the list was away from it
			int _dayTop;        // the row the day's band last stood for: where ShowDay looks from
			int64_t _dayTs;     // a message's time of the band's day; 0: no band
			double _nearbyAt;   // the offset TellNearby last worked at
			Controls::HoldGesture^ _hold;
			Windows::UI::Xaml::Input::HoldingEventHandler^ _holding;
			ULONGLONG _heldAt;  // the last hold, from either recognizer
			int _subscription;  // MessageModel's
			bool _selecting;
			bool _far;
			int _newBelow;
			std::vector<ViewModels::MessageItem^> _entering;  // to move in when their containers show
		};
	}
}
