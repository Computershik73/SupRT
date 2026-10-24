//
// LargeEmojiMessageView.h
// One to three emoji alone, large and without a bubble - WhatsApp 2.16's
// LargeEmojiMessageViewPanel (128 -> 102.4), drawn by the packaged emoji
// font instead of its sprites (spec UI §6.8); the footer's room after them,
// as in a text (RichParagraph).
//
// Template in Themes/Messages.xaml. UI thread only.
//

#pragma once

#include "ViewModels\MessageItem.h"

namespace Sup
{
	namespace Controls
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class LargeEmojiMessageView sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			LargeEmojiMessageView();

		internal:
			void Show(ViewModels::MessageItem^ item, Windows::Foundation::Size footer);

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void Fill();

			ViewModels::MessageItem^ _item;
			Windows::Foundation::Size _footer;
			Windows::UI::Xaml::Controls::RichTextBlock^ _text;
		};
	}
}
