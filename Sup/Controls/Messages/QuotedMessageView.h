//
// QuotedMessageView.h
// The quote of a reply, above the bubble's content - WhatsApp 2.18's
// QuotedMessageViewPanel (2.16 had no replies) in 2.16's measures: the
// panel's white at 51/255, a white bar 3.2 (4 x 0.8) at the left, the quoted
// author ("You", a name or a number) at 17.6 SemiBold and the quoted text at
// 16, up to three lines (its MaxHeight of 1.5 thumbnails); 4.8 below it to
// the content. WhatsApp's thumbnail of a quoted photo is left out: the quote
// carries the text Sup stored, not the media.
//
// A tap scrolls the list to the quoted message when it is in the window
// (MessageBubble::QuoteTapped, set by the list).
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
		public ref class QuotedMessageView sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			QuotedMessageView();

		internal:
			void Show(ViewModels::MessageItem^ item);

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void Fill();
			void OnClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);

			ViewModels::MessageItem^ _item;
			Windows::UI::Xaml::FrameworkElement^ _root;
			Windows::UI::Xaml::Controls::TextBlock^ _author;
			Windows::UI::Xaml::Controls::TextBlock^ _text;
			Windows::UI::Xaml::Shapes::Rectangle^ _bar;
		};
	}
}
