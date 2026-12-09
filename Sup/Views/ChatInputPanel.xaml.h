//
// ChatInputPanel.xaml.h
// What sits under a chat's messages (spec UI §5.5): WhatsApp 2.16's
// ChatInputPanel - the input box, the reply being written above it (2.18;
// modern Metro: its line grows out from under the box and goes back, 250 ms),
// and the room under it where the attach panel replaces the keyboard
// (ChatPage.InputMode.Attachment; ChatPage decides the mode, as there). The
// text is the page's: it keeps a draft per chat, in memory.
//
// The microphone (2.16's, reworked 2026-11-11 at the user's wish): a buzz
// (VibrationDevice: felt in silent mode too, where 2.16's tones were not) and,
// held 0.25 s, the recording (Services/VoiceRecorder) - the box slides away to
// the left, the recording panel fades in. Released, the voice note goes
// (VoiceReady with its Ogg/Opus). Slid left (the microphone stands at the
// right since 2026-11-14, as the artifact has it), the microphone and "slide to
// cancel" travel with the finger, the text fading; past 200 it is cancelled.
// Slid up past 60 it locks (a ring with a lock comes up out of the microphone
// and shows the way, following the finger, and fills with the accent when
// locked, staying): it records on after the release and the microphone turns
// "send" - a new tap sends, a new slide left from it cancels; there is no
// "cancel" to tap.
// The finger that locked is done: its release sends nothing and its moves
// cancel nothing (both did, and a locked note went at the release). When what
// happens is Data/micflow's state machine (MicFlow, host-tested in
// tst_micflow); here only how it looks and the recorder. A tap that let go before the
// recording began shakes the microphone and draws the box back from the right
// for 1.5 s, uncovering "press and hold to record" (2.16's warning, kept) - by
// its clip's edge, not its Width, which laid the row out every frame on the UI
// thread and stuttered when that thread was busy.
//
// The reply line and the attach room come and go by one slide (Slide, probe
// D4): the layout changes at once and transforms carry the eye - one at a
// time; a new one ends the last where it was going (EndSlide).
//
// UI thread only.
//

#pragma once

#include <functional>
#include <memory>
#include <vector>

#include "Data\micflow.h"
#include "Services\VoiceRecorder.h"
#include "Views\ChatInputPanel.g.h"
#include "ViewModels\MessageItem.h"

namespace Sup
{
	namespace Views
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class ChatInputPanel sealed
		{
		public:
			ChatInputPanel();

		internal:
			Platform::String^ Text() { return Box->Text(); }
			void SetText(Platform::String^ text) { Box->SetText(text); }
			void FocusText() { Box->FocusText(); }
			void Insert(Platform::String^ text) { Box->Insert(text); }
			void Backspace() { Box->Backspace(); }
			std::function<void()> TextChanged;
			// A voice note recorded and made Ogg/Opus: its file, to send.
			std::function<void(const std::wstring &ogg)> VoiceReady;
			// The recording panel is up, and it came or went (the page's "down"
			// button stands where the lock's ring comes up).
			bool Recording() const { return _recording; }
			std::function<void()> RecordingChanged;
			// The page goes: a recording under way is dropped.
			void CancelRecording();

			// The message the next text answers and who wrote it ("You", a name);
			// nullptr: none. Its line grows over the input and goes again in
			// 250 ms (modern Metro §6.3), moving MovesWith with its edge.
			void SetReply(ViewModels::MessageItem^ item, Platform::String^ author);
			// What goes up and down with the reply line's edge (the message list;
			// its RenderTransform a TranslateTransform).
			Windows::UI::Xaml::UIElement^ MovesWith;
			ViewModels::MessageItem^ Reply() const { return _reply; }

			// The attach panel's room, height DIP; 0: closed. slide: it comes up
			// from under the page's bottom, the input line on it, and goes back
			// there (not when the keyboard is in that room or about to be).
			// Closed with a slide and opened again before it has gone, the room
			// stays as it is (the other panel's turn).
			void ShowAttach(double height, bool slide);
			bool AttachShown() const { return _attach; }
			Windows::UI::Xaml::Controls::Grid^ AttachPanelHost() { return AttachHost; }
			// The page's bottom moved by this much at once (the keyboard, the open
			// app bar): the panel and the list go the way in sight - from where
			// they stood (from DIP lower; negative: higher) to their place.
			void Shift(double from);

			// MicFlow's ports.
			bool RecorderBusy() const { return _recorder.Active(); }
			void Shake();
			void ShowHint(bool on);
			void ShowRecording(bool on);
			void StartRecorder();
			void StopRecorder(bool send);
			void FollowLock(double up);
			void FollowSlide(double left);
			void Lock();

		private:
			void OnDismissReply(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnReplySized(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
			void Slide(double by, bool in, const std::vector<Windows::UI::Xaml::UIElement^> &parts, std::function<void()> gone);
			void EndSlide();  // the slide under way is at its end now
			void OnMicPressed(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void OnMicMoved(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void OnMicReleased(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void OnMicLost(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void OnTick();

			Services::VoiceRecorder _recorder;
			std::shared_ptr<sup::data::MicPorts> _micPorts;
			std::shared_ptr<sup::data::MicFlow> _mic;  // after its ports: gone before them
			Windows::UI::Xaml::DispatcherTimer^ _timer;  // the recording's clock
			Windows::UI::Xaml::Media::Animation::Storyboard^ _bob;  // the lock's chevron, while it shows
			bool _recording;     // the recording panel is up
			bool _hinting;       // the box is drawn back over the hint
			int _ticks;

			ViewModels::MessageItem^ _reply;
			Windows::UI::Xaml::Media::Animation::Storyboard^ _slideBoard;  // the line or the room coming or going
			std::function<void()> _slideGone;  // what leaves the layout at its end
			unsigned _slideRun;  // which board is the last begun
			bool _attach;
			bool _attachLeaving;  // the room is sliding out
		};
	}
}
