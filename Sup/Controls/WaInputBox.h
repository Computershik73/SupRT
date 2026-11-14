//
// WaInputBox.h
// The chat's input box - WhatsApp 2.16's EmojiTextBox as ChatInputPanel uses
// it (no accent highlight): a box white at .85 while it has no focus (modern
// Metro, the artifact's ".fld"; 2.16's light grey) and white with it
// (EmojiTextBoxViewModel: on the dark theme without AccentHighlight the
// border takes the box's colour, so border and box are one), no tail (2.16's
// OuterPolygon is gone with modern Metro), the text black, wrapped, growing
// up to the panel's MaxHeight and scrolling then; while empty, "Type a
// message" in its place (the box's own part: the TextBox's template has none).
//
// The TextBox inside has a template of its own (Themes/WhatsApp.xaml): the
// phone's paints its own white focus state and border over WhatsApp's. It
// takes the emoji font list (spec UI §6.8), colour fonts and InputScope Chat
// (the phone's keyboard with its emoji key and word suggestions).
//
// UI thread only.
//

#pragma once

#include <functional>

namespace Sup
{
	namespace Controls
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class WaInputBox sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			WaInputBox();

		internal:
			Platform::String^ Text();
			void SetText(Platform::String^ text);
			// Focus to the text (the phone's keyboard comes up), or away from it to
			// the page (the keyboard goes: WinRT 8.1 has no InputPane.TryHide).
			void FocusText();
			// The emoji keyboard's: text at the caret (over the selection), and
			// the whole character before it away (Data/emoji previousCharacter).
			void Insert(Platform::String^ text);
			void Backspace();
			std::function<void()> TextChanged;

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void ShowFocus(bool focused);
			void ShowHint();  // the words while there is no text

			Windows::UI::Xaml::Controls::TextBox^ _text;
			Windows::UI::Xaml::Controls::Border^ _box;
			Windows::UI::Xaml::Controls::TextBlock^ _hint;
			Platform::String^ _pending;  // text set before the template came
		};
	}
}
