//
// RevokedMessageView.h
// A message deleted for everyone - WhatsApp 2.18's RevokedMessageViewPanel
// (2.16 had none) in 2.16's measures: the "deleted" icon 16 (20 x 0.8) and
// the words ("You deleted this message" / "This message was deleted",
// MessageItem's text) at 19.2 (24 x 0.8) in italics, both at 0.65 opacity;
// the footer's room at the end, as in a text. WhatsApp's RichTextBox kept 12
// of padding between the two; WinRT's RichTextBlock has none, so the words
// have that 9.6 as a margin.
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
		public ref class RevokedMessageView sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			RevokedMessageView();

		internal:
			void Show(ViewModels::MessageItem^ item, Windows::Foundation::Size footer, bool underAuthor);

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void Fill();

			ViewModels::MessageItem^ _item;
			Windows::Foundation::Size _footer;
			bool _underAuthor;
			Windows::UI::Xaml::FrameworkElement^ _icon;
			Windows::UI::Xaml::Controls::RichTextBlock^ _text;
		};
	}
}
