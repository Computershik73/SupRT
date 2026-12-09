//
// StickerMessageView.h
// A sticker - WhatsApp 2.18's StickerMessageViewPanel (2.16 had none) in 2.16's
// measures: no bubble, a square 152 (190 x 0.8) with 12.8 above and 25.6 below
// it. Stickers are WebP, which WinRT 8.1 does not decode: once the file is
// here, Services/StickerCache has the core make it PNG and the square shows
// it; until then the sticker icon and WhatsApp's word for it (MediaSticker),
// and it downloads by itself once shown (a failed one by a tap). A load for an earlier message of a recycled bubble
// is dropped by a generation number.
//
// Template in Themes/Messages.xaml. UI thread only.
//

#pragma once

#include <string>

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
			void OnTapped(Platform::Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e);

			ViewModels::MessageItem^ _item;
			Windows::UI::Xaml::Controls::TextBlock^ _word;
			Windows::UI::Xaml::UIElement^ _placeholder;
			Windows::UI::Xaml::Controls::Image^ _picture;
			std::string _shownPath;  // the WebP the picture is of
			unsigned _generation;
		};
	}
}
