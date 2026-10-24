//
// TextMessageView.h
// The inside of a text bubble - WhatsApp 2.16's TextMessageViewPanel: one
// RichTextBlock, white (RichParagraph: markers, links, emoji in their font,
// the footer's room at the end). WhatsApp kept a plain TextBlock for texts
// without rich content and a RichTextBox for the rest; WinRT's RichTextBlock
// is cheap enough to be the one (the probes' 500 rows scrolled at 63-65
// frames/s on the emulators). Its top margin is 4 x 0.8 below the bubble's
// edge, -2 x 0.8 under an author line (TextMessageViewPanel.Render).
//
// Revoked, unsupported and the kinds the next views take until they are
// built show their text here too.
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
		public ref class TextMessageView sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			TextMessageView();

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
