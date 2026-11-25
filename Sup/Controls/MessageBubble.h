//
// MessageBubble.h
// One row of the chat (spec UI §6.2): WhatsApp 2.16's MessageBubbleContainer
// and MessageBubble - which columns it takes (incoming the left 75 %, ours
// the right, the divider all), the background (accent / dark accent), the
// tail, the author of a group's first message in a run, the content and the
// footer, its margins from its place in the run (Data/bubblelayout); and
// under it the reactions (Sup's, spec UI §7). Large emoji have no bubble.
//
// The inside is a view per kind (Controls/Messages): the bubble keeps each
// view it has made and swaps one in only when the kind changes - a recycled
// row of the same kind fills the view it has (WhatsApp's MessageViewPanel
// pool, per bubble here: no shared static list of XAML objects). A reply's
// quote stands above the view. Each kind brings its own margins and footer
// place (WhatsApp's ViewPanelMargin / FooterMargin per view model): media
// take the content width whole, a photo's footer lies on it, stickers and
// large emoji have no bubble.
//
//   <c:MessageBubble Item="{Binding}"/>   (in the list's DataTemplate)
//
// As ChatItemControl: no {Binding} inside, one PropertyChanged("") of the
// item fills it again; "Thumb" and "Progress" go to the view alone. It hears
// its item through a weak reference to itself.
//
// Modern Metro (spec M §6.3, the artifact's chat): someone else's bubble on
// WaIncomingBrush, ours on the accent; the footer (time, ticks, star) on every
// bubble, in a zone of its own along the bottom edge (at the end of the last
// line it lay on texts and buttons) - on a picture alone it lies on the
// picture; the day's title over a day's first message; calls and "N unread" a
// line across the feed, not a band. Swiped right (spec M §6.3, probe D3), a
// bubble follows the finger past 12 DIP, up to 90, the reply's sign - put by
// its transform in the middle of the room the bubble leaves - showing on the
// way to 60 - but only a finger that went sideways by then (not along a
// scroll's arc; OnPressed / OnMoved keep its way up and down), and not once
// the list scrolls under it (Scrolled): bubbles jumped right and back under a
// scrolling finger. The bubble's buttons (a picture, a document, a quote) take
// its manipulation mode (MessageMedia SwipeWithBubble), so a swipe begun on
// them is the bubble's, and the release that ends it is no tap (JustSwiped);
// each swipe moves a transform of its own. Let go past 60 it is a reply (Swiped), and it slides back in 300 ms
// whatever ended the swipe - the manipulation's end, the list's scroll taking
// the finger (PointerCaptureLost), or the finger off the glass as the window
// saw it (CoreWindow.PointerReleased: a fast flick's bubble stayed put without
// it on the phone). Photos, videos and albums are tiles with no
// padding and no tail, the footer on the picture; documents, contacts and places bands
// on the bubble. An album's folded member is no row at all (collapsed).
//
// Template in Themes/Messages.xaml; registered in App::App. UI thread only.
//

#pragma once

#include <string>

#include "Controls\MessageFooter.h"
#include "ViewModels\MessageItem.h"

namespace Sup
{
	namespace Controls
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class MessageBubble sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			MessageBubble();

			// A ViewModels::MessageItem (Object: what {Binding} hands over).
			property Platform::Object^ Item
			{
				Platform::Object^ get();
				void set(Platform::Object^ value);
			}
			static property Windows::UI::Xaml::DependencyProperty^ ItemProperty
			{
				Windows::UI::Xaml::DependencyProperty^ get() { return s_itemProperty; }
			}

		internal:
			static void Register();
			// The bubble itself (not the whole row): where a menu stands.
			Windows::UI::Xaml::FrameworkElement^ BubblePart() { return _bubble; }
			// A quote was tapped: the quoted message's id. Set by the list on the
			// UI thread while it is loaded (one chat page).
			static std::function<void(int64_t)> QuoteTapped;
			// The day's title over this bubble was tapped: the message's time (ms),
			// for the chat's day picker. Set as QuoteTapped.
			static std::function<void(int64_t)> DayTapped;
			// A bubble got its template, in its row: the list sets the row upright
			// (set once, by the app's one message list).
			static std::function<void(MessageBubble^)> Made;
			// A bubble swiped right past 60 (a reply). Set as QuoteTapped.
			static std::function<void(ViewModels::MessageItem^)> Swiped;
			// A bubble moved under a finger a moment ago: the release that ends a
			// swipe begun on a picture or a quote is not a tap on it (their
			// buttons ask).
			static bool JustSwiped();
			// The list scrolled: a finger not swiping yet is not going to (the list calls it).
			static void Scrolled();
			// Within a few screens of what is shown (the list says): only then
			// does its picture hold a bitmap - the list makes every row of the
			// window, and a chat of photos held them all decoded.
			void SetNearby(bool nearby);
			// Fills it again: the list's check boxes came or went (SetBubblesSelecting).
			void Refresh() { Show(); }

		protected:
			virtual void OnApplyTemplate() override;

		private:
			static void OnItemChanged(Windows::UI::Xaml::DependencyObject^ target,
				Windows::UI::Xaml::DependencyPropertyChangedEventArgs^ e);
			void Listen(ViewModels::MessageItem^ item);
			void Show();
			void ShowDivider(ViewModels::MessageItem^ item);
			Windows::UI::Xaml::Controls::Control^ ViewFor(sup::data::MessageKind kind);
			Windows::UI::Xaml::Controls::Control^ Swap(Windows::UI::Xaml::Controls::Control^ view);
			void ShowQuote(ViewModels::MessageItem^ item);
			void OnAvatarClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void ShowAvatar(ViewModels::MessageItem^ item, bool shown);
			void ShowProgress();
			void OnPressed(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void OnMoved(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void OnSwipeStarted(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationStartedRoutedEventArgs^ e);
			void OnSwipeDelta(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationDeltaRoutedEventArgs^ e);
			void OnSwipeCompleted(Platform::Object^ sender, Windows::UI::Xaml::Input::ManipulationCompletedRoutedEventArgs^ e);
			void OnSwipeLost(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void SwipeBack();     // to its place, 300 ms; a reply when it was past 60
			void SwipeReset();    // in its place at once (a recycled row)
			static void OnFingerUp();

			ViewModels::MessageItem^ _item;
			Windows::Foundation::EventRegistrationToken _token;
			Windows::UI::Xaml::Controls::Control^ _views[14];  // by sup::data::MessageKind
			Windows::UI::Xaml::Controls::Control^ _album;      // an album's mosaic (AlbumMessageView)

			Windows::UI::Xaml::Controls::Grid^ _root;
			Windows::UI::Xaml::Controls::TextBlock^ _day;
			Windows::UI::Xaml::Media::TranslateTransform^ _shift;  // the swipe's
			Windows::UI::Xaml::FrameworkElement^ _sign;
			Windows::UI::Xaml::Media::TranslateTransform^ _signShift;
			double _signLeft;     // the bubble's left edge in the row, as the swipe began
			double _pressY;       // where the finger came down, in the window
			bool _pressOnSlider;  // it came down on a Slider (a voice note's bar): no swipe
			double _strayed;      // its farthest way up or down since
			bool _swipeArmed;     // it went sideways: the bubble follows it
			bool _swipeDead;      // it scrolls: the bubble stays
			bool _swipeBuzzed;    // past the reply's mark once: the motor said so
			bool _nearby;         // SetNearby
			Windows::UI::Xaml::Media::Animation::Storyboard^ _swipeBoard;  // on its way back
			unsigned _swipeRun;   // which board is the last begun (its Completed is its own)
			Windows::UI::Xaml::Controls::Grid^ _bubble;
			Windows::UI::Xaml::Shapes::Polygon^ _tail;
			Windows::UI::Xaml::Media::CompositeTransform^ _tailTransform;
			Windows::UI::Xaml::Shapes::Rectangle^ _background;
			Windows::UI::Xaml::Controls::TextBlock^ _author;
			Windows::UI::Xaml::UIElement^ _authorLine;
			Windows::UI::Xaml::FrameworkElement^ _avatarBox;  // a Button: the author's info
			Windows::UI::Xaml::UIElement^ _bubbleTap;          // the bubble's own press (its tilt)
			Windows::UI::Xaml::Controls::Image^ _avatar;
			std::string _avatarPath;  // the author's picture shown (or "" the default)
			unsigned _avatarGeneration;
			Windows::UI::Xaml::Controls::Border^ _content;
			Windows::UI::Xaml::Controls::Grid^ _inside;   // the quote above the view
			Windows::UI::Xaml::Controls::Control^ _quote;
			Windows::UI::Xaml::Controls::Control^ _view;  // the one shown
			MessageFooter^ _footer;
			Windows::UI::Xaml::Controls::TextBlock^ _reactions;
			Windows::UI::Xaml::Media::Brush^ _incoming;   // the theme's, once per bubble
			Windows::UI::Xaml::Media::Brush^ _outgoing;
			Windows::UI::Xaml::Media::Brush^ _divider;

			static Windows::UI::Xaml::DependencyProperty^ s_itemProperty;
		};
	}
}
