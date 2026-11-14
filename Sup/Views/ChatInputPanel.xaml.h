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
// the right, the recording panel fades in. Released, the voice note goes
// (VoiceReady with its Ogg/Opus). Slid right, the microphone and "slide to
// cancel" travel with the finger, the text fading; past 200 it is cancelled.
// Slid up past 60 it locks (a Metro tile with a lock over the microphone shows
// the way, following the finger, and turns the accent when locked, staying):
// it records on after the release and the microphone turns "send" - a new
// tap sends, a new slide right from it cancels; there is no "cancel" to tap.
// The finger that locked is done: its release sends nothing and its moves
// cancel nothing (both did, and a locked note went at the release). A tap that let go before the
// recording began shakes the microphone and draws the box back from the left
// for 1.5 s, uncovering "press and hold to record" (2.16's warning, kept).
//
// UI thread only.
//

#pragma once

#include <functional>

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

			// The attach panel's room, height DIP; 0: closed.
			void ShowAttach(double height);
			bool AttachShown() const { return _attach; }
			Windows::UI::Xaml::Controls::Grid^ AttachPanelHost() { return AttachHost; }

		private:
			void OnDismissReply(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnMicPressed(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void OnMicMoved(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void OnMicReleased(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void OnMicLost(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void BeginRecording();
			void EndRecording(bool send);
			void ShowRecording(bool on);
			void Lock();
			void ShowHint(bool on);
			void OnTick();

			Services::VoiceRecorder _recorder;
			Windows::UI::Xaml::DispatcherTimer^ _timer;
			Windows::UI::Xaml::DispatcherTimer^ _delay;  // the 0.25 s before recording
			Windows::UI::Xaml::DispatcherTimer^ _hintTimer;  // the hint's 1.5 s
			Windows::UI::Xaml::Media::Animation::Storyboard^ _bob;  // the lock's chevron, while it shows
			double _pressX, _pressY;  // where the finger came down, in the panel
			bool _pressed;       // the finger is on the microphone
			bool _cancelled;     // slid away: nothing to send
			bool _recording;     // the recording panel is up
			bool _locked;        // slid up: it records on without the finger
			bool _lockingPress;  // the finger on the microphone is the one that locked it
			bool _hinting;       // the box is drawn back over the hint
			int _ticks;

			ViewModels::MessageItem^ _reply;
			Windows::UI::Xaml::Media::Animation::Storyboard^ _replyBoard;  // the line coming or going
			unsigned _replyRun;  // which board is the last begun
			bool _attach;
		};
	}
}
