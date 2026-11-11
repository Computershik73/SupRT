//
// EmojiPanel.xaml.h
// WhatsApp 2.16's emoji keyboard (EmojiKeyboard / EmojiPickerModel), in the
// keyboard's place as the attach panel is (ChatPage). Its emoji are its own
// list - emoji_picker_model.json from the 2.16 XAP, eight categories in
// WhatsApp's order - read once per run off the UI thread (a StorageFile and
// Windows.Data.Json), shared by every panel. "Recent" is first, as there:
// the last 32 picked, newest first, kept in Settings.
//
// A cell shows the emoji through Data/emoji's emojiFontText (the keycaps live
// at private codes in the packaged font); what is picked is the emoji itself.
// Delete takes the whole character before the caret (Data/emoji's
// previousCharacter) - the page does it on the input box.
//
// UI thread only.
//

#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Views\EmojiPanel.g.h"

namespace Sup
{
	namespace Views
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class EmojiPanel sealed
		{
		public:
			EmojiPanel();

		internal:
			std::function<void(Platform::String^ emoji)> Picked;
			std::function<void()> Deleted;

		private:
			void ShowCategory(int index);  // 0: recent, 1..8: WhatsApp's
			void OnEmojiClick(Platform::Object^ sender, Windows::UI::Xaml::Controls::ItemClickEventArgs^ e);
			void RememberRecent(const std::wstring &emoji);

			std::vector<Windows::UI::Xaml::Controls::BitmapIcon^> _icons;
			std::vector<std::wstring> _shown;  // the category on screen: what each cell picks
			int _category;
		};
	}
}
