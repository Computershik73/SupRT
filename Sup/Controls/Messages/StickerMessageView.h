//
// StickerMessageView.h
// A sticker - WhatsApp 2.18's StickerMessageViewPanel (2.16 had none) in 2.16's
// measures: no bubble, a square 152 (190 x 0.8) with 12.8 above and 25.6 below
// it. Stickers are WebP, which WinRT 8.1 does not decode, so the square
// shows the sticker icon and WhatsApp's word for it (MediaSticker) until the
// core hands out stickers as PNG (plan U3).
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
		public ref class StickerMessageView sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			StickerMessageView();

		internal:
			void Show(ViewModels::MessageItem^ item);

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void Fill();

			ViewModels::MessageItem^ _item;
			Windows::UI::Xaml::Controls::TextBlock^ _word;
		};
	}
}
