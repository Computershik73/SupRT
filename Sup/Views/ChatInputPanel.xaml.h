//
// ChatInputPanel.xaml.h
// What sits under a chat's messages (spec UI §5.5): WhatsApp 2.16's
// ChatInputPanel - the input box, the reply being written above it (2.18),
// and the room under it where the attach panel replaces the keyboard
// (ChatPage.InputMode.Attachment; ChatPage decides the mode, as there). The
// text is the page's: it keeps a draft per chat, in memory.
//
// The microphone is 2.16's: pressed, the start tone and, 0.25 s later, the
// recording (Services/VoiceRecorder) with its panel over the box; released,
// the voice note goes (VoiceReady with its Ogg/Opus); slid right past 280
// (350 x 0.8) it is cancelled, the "slide to cancel" fading on the way from
// 60 (75 x 0.8). A release before the recording began says "press and hold
// to record" for a moment, as 2.16's warning did.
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
			// nullptr: none.
			void SetReply(ViewModels::MessageItem^ item, Platform::String^ author);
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
			void OnTick();

			Services::VoiceRecorder _recorder;
			Windows::UI::Xaml::DispatcherTimer^ _timer;
			Windows::UI::Xaml::DispatcherTimer^ _delay;  // the 0.25 s before recording
			double _pressX;      // where the finger came down, in the panel
			bool _pressed;       // the finger is on the microphone
			bool _cancelled;     // slid away: nothing to send
			int _ticks;

			ViewModels::MessageItem^ _reply;
			bool _attach;
		};
	}
}
