//
// AlbumMessageView.h
// Four or more photos and videos of one album sent in a row (modern Metro
// M3, spec M §6.3): one mosaic of 2 x 2 tiles instead of a tile each - the
// newest message of the album holds it (Data/bubblelayout albumRoles), the
// others fold away. The first four by time; past four, "+N" on the fourth
// (WhatsApp's rule). A tile opens its own message (OpenOrDownload), as a
// photo's tap. The footer lies on the mosaic over a shade, as on a photo.
//
// Each tile's picture comes as a photo's (PictureLoader): its file, else its
// preview - which arrives on the member's item; MessageModel then raises
// "Thumb" on the album's holder, which fills the mosaic again.
//
// Template in Themes/Messages.xaml. UI thread only.
//

#pragma once

#include <memory>

#include "Controls\Messages\MessageMedia.h"
#include "ViewModels\MessageItem.h"

namespace Sup
{
	namespace Controls
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class AlbumMessageView sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			AlbumMessageView();

		internal:
			// timed: the footer lies on it (its shade shows).
			void Show(ViewModels::MessageItem^ item, bool timed);
			// Its pictures hold bitmaps only while the row is near the screen (MessageBubble::SetNearby).
			void SetNearby(bool nearby);
			// A member's transfer moved (MessageModel raises "Progress" on the holder):
			// the tiles' buttons and bars.
			void ShowProgress();

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void Fill();
			void OnTile(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnButton(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);

			ViewModels::MessageItem^ _item;
			bool _timed;
			bool _nearby;
			Windows::UI::Xaml::FrameworkElement^ _grid;
			Windows::UI::Xaml::UIElement^ _shade;
			Windows::UI::Xaml::UIElement^ _more;
			Windows::UI::Xaml::Controls::TextBlock^ _moreText;
			Windows::UI::Xaml::Controls::Button^ _tiles[4];
			std::shared_ptr<PictureLoader> _loaders[4];
			Windows::UI::Xaml::Controls::Button^ _buttons[4];
			Windows::UI::Xaml::Controls::ProgressBar^ _bars[4];
		};
	}
}
