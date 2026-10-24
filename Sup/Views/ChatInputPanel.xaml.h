//
// ChatInputPanel.xaml.h
// What sits under a chat's messages (spec UI §5.5): WhatsApp 2.16's
// ChatInputPanel - the input box, the reply being written above it (2.18),
// and the room under it where the attach panel replaces the keyboard
// (ChatPage.InputMode.Attachment; ChatPage decides the mode, as there). The
// text is the page's: it keeps a draft per chat, in memory.
//
// UI thread only.
//

#pragma once

#include <functional>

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
			std::function<void()> TextChanged;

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

			ViewModels::MessageItem^ _reply;
			bool _attach;
		};
	}
}
