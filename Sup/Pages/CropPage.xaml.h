//
// CropPage.xaml.h
// The square of a picked picture that becomes our profile photo (UI spec
// §5.8, WhatsApp 2.16's crop after its picker): the picture fills a square as
// wide as the page and is moved and zoomed in it (a ScrollViewer, up to 4x);
// "done" sends what the square shows. Before, baileys cut the centre.
//
// The square is taken as it is drawn (RenderTargetBitmap of the scroller, at
// the screen's pixels) and written as a JPEG into sup\outbox for
// UpdateProfile - no crop arithmetic over the file's own pixels, whose
// orientation XAML and the decoder do not agree on. The cost: the photo is at
// most as wide as the screen in pixels (480 on a Lumia 520; WhatsApp keeps 640).
//
// The same square makes a sticker of a photo (the stickers tab's "+"): the
// parameter is then "<jid>|<path>", the square is taken at 512x512 as a PNG,
// the core makes WhatsApp's WebP of it (sup_image_png_to_webp, off the UI
// thread) and it goes to that chat as a sticker. The whole square is the
// sticker: no cut-out of the background.
//
// The parameter is the picked file's copy (a path under LocalFolder,
// Services/PickerContinuation). Back leaves without sending. Not cached.
// UI thread only.
//

#pragma once

#include <string>

#include "Pages\CropPage.g.h"

namespace Sup
{
	namespace Pages
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class CropPage sealed
		{
		public:
			CropPage();

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;
			virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			void OnDoneClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);

			std::string _jid;  // a sticker for this chat; "" - our profile photo
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
