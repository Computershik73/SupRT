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
// Modern Metro (§6.9): no title, the picture over the whole page - a copy of it
// under the square's scroller follows its offset and zoom (ViewChanging), dimmed
// by 60 % above and below the square - and the thirds over the square while the
// picture moves. "Done" and "cancel" in the bar.
//
// A new group's icon too (NewGroupPage): the parameter "@group|<path>", the
// square written as for the profile photo and handed to NewGroupPage::SetPicture,
// which sends it once the group is made.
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
			void OnCancelClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnStageSized(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
			void OnViewChanging(Platform::Object^ sender, Windows::UI::Xaml::Controls::ScrollViewerViewChangingEventArgs^ e);
			void OnViewChanged(Platform::Object^ sender, Windows::UI::Xaml::Controls::ScrollViewerViewChangedEventArgs^ e);
			void Follow(double x, double y, double zoom);  // the copy where the scroller's picture is

			std::string _jid;  // a sticker for this chat; "" - our profile photo
			bool _group;  // a new group's icon (the parameter's "@group")
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
