//
// UnsupportedMessageView.h
// A message Sup cannot show (a poll, a kind it does not know) - WhatsApp
// 2.16's UnsupportedMessageViewPanel: its words at 22.4 (28 x 0.8), wrapped,
// at 0.65 opacity, the footer's room at the end. WhatsApp said
// MessageNotSupported ("...WhatsApp on Windows Phone doesn't support it.
// <a>Learn more</a>"), which names another app and links to its FAQ; Sup
// says its short UnsupportedMessage.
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
		public ref class UnsupportedMessageView sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			UnsupportedMessageView();

		internal:
			void Show(ViewModels::MessageItem^ item, Windows::Foundation::Size footer, bool underAuthor);

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void Fill();

			ViewModels::MessageItem^ _item;
			Windows::Foundation::Size _footer;
			bool _underAuthor;
			Windows::UI::Xaml::Controls::RichTextBlock^ _text;
		};
	}
}
