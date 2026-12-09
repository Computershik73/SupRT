//
// EmojiPanel.xaml.h
// WhatsApp 2.16's emoji keyboard (EmojiKeyboard / EmojiPickerModel), in the
// keyboard's place as the attach panel is (ChatPage). Its emoji are its own
// list - emoji_picker_model.json from the 2.16 XAP, eight categories in
// WhatsApp's order - read once per run off the UI thread (a StorageFile and
// Windows.Data.Json), shared by every panel. "Recent" is first, as there:
// the last 32 picked, newest first, kept in Settings.
//
// The emoji are rows of a list (EmojiPanel.xaml says why): one item a row,
// filled by its index as it comes into sight, in two phases - the row at
// once, its glyphs when the list has time; a tap is the row's. The cell under
// the finger is tinted by the panel's one PressMark, set under it on press and
// hidden as the finger lifts or the list takes it for a scroll; the rows have a
// bare item template (the phone's tilted the whole row - the author's word,
// 2026-12-09; a fade per tap, made each time, was its own storyboard).
//
// A cell shows the emoji through Data/emoji's emojiFontText (the keycaps live
// at private codes in the packaged font); what is picked is the emoji itself.
// Delete takes the whole character before the caret (Data/emoji's
// previousCharacter) - the page does it on the input box.
//
// The last tab is the stickers' (2.18 had them, Sup has them): the favorites
// set on the phone, then those of every chat (Data/queries readStickers, the
// newest 60), each shown as Services/StickerCache's PNG; a tap sends that
// WebP as it is (StickerPicked).
//
// Under the tab shown a line of 2.5 in the accent slides to the one picked
// (modern Metro §6.9). The spec's line follows a swipe between categories; the
// panel has none (a tap on a tab is the way), so it slides on the tap.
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
			std::function<void(const std::string &webp)> StickerPicked;
			// The stickers tab's first tile, "+": a sticker from a photo (the page picks and crops it).
			std::function<void()> StickerNew;

		private:
			void ShowCategory(int index);  // 0: recent, 1..8: WhatsApp's, 9: stickers
			void OnRowChanging(Windows::UI::Xaml::Controls::ListViewBase^ sender,
				Windows::UI::Xaml::Controls::ContainerContentChangingEventArgs^ args);
			void OnRowTapped(Platform::Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e);
			void OnRowPressed(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void OnRowLifted(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void OnDelete(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void RememberRecent(const std::wstring &emoji);
			void ShowStickers();
			void OnStickerClick(Platform::Object^ sender, Windows::UI::Xaml::Controls::ItemClickEventArgs^ e);

			std::vector<Windows::UI::Xaml::Controls::BitmapIcon^> _icons;
			std::vector<std::wstring> _shown;  // the category on screen: what each cell picks
			int _category;
			int _columns;  // cells in a row, by the page's width
			Windows::Foundation::TypedEventHandler<Windows::UI::Xaml::Controls::ListViewBase^,
				Windows::UI::Xaml::Controls::ContainerContentChangingEventArgs^>^ _rowHandler;
			std::vector<std::string> _stickers;  // the stickers tab's WebP files, as its items
		};
	}
}
