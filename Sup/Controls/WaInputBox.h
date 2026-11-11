//
// WaInputBox.h
// The chat's input box - WhatsApp 2.16's EmojiTextBox as ChatInputPanel uses
// it (ShowTail, no accent highlight): a box light grey while it has no focus
// and white with it (EmojiTextBoxViewModel: on the dark theme without
// AccentHighlight the border takes the box's colour, so border and box are
// one), a tail at its bottom right in the same colour (its OuterPolygon; the
// InnerPolygon drew the box's colour over it - one colour here), the text
// black, wrapped, growing up to the panel's MaxHeight and scrolling then.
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

			Windows::UI::Xaml::Controls::TextBox^ _text;
			Windows::UI::Xaml::Controls::Border^ _box;
			Windows::UI::Xaml::Shapes::Polygon^ _tail;
			Platform::String^ _pending;  // text set before the template came
		};
	}
}
