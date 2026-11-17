//
// ImageMessageView.h
// A photo or a video - WhatsApp 2.16's ImageMessageViewPanel as modern Metro's
// tile (M3, the artifact's ".bub.pic"): the picture TileWidth wide with no
// padding, its height by the picture's shape (ImageMessageViewModel: wide
// pictures down to width / 2.4, tall ones square), on the inactive grey until
// the preview comes; the round button in its middle (download while a photo
// is not on the phone; a video's always: download, then play -
// VideoMessageViewModel), a transfer's bar along its bottom (determinate when
// the core reports progress), a video's duration (its size before the
// download) at the top left; the caption and the bubble's footer on the
// picture at its bottom, over a shade.
//
// The picture is the downloaded photo itself, decoded at the shown width,
// else the core's preview (PictureLoader). A tap opens it with the phone's
// app, or downloads it (OpenOrDownload); there is no viewer of Sup's own yet
// (U4, ViewPicturePage).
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
		public ref class ImageMessageView sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			ImageMessageView();

		internal:
			// footer: the footer's size, kept free at the end of the caption.
			void Show(ViewModels::MessageItem^ item, Windows::Foundation::Size footer);
			void ShowProgress();
			// The picture holds a bitmap only while the row is near the screen (MessageBubble::SetNearby).
			void SetNearby(bool nearby);
			// The footer lies on the picture (no caption, a picture shown).
			bool FooterOnPicture() const { return _footerOnPicture; }

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void Fill();
			void OnClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnButton(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);

			ViewModels::MessageItem^ _item;
			Windows::Foundation::Size _footer;
			bool _footerOnPicture;
			bool _nearby;
			std::unique_ptr<PictureLoader> _loader;
			Windows::UI::Xaml::FrameworkElement^ _picture;
			Windows::UI::Xaml::FrameworkElement^ _shade;
			Windows::UI::Xaml::Controls::TextBlock^ _info;
			Windows::UI::Xaml::Controls::Button^ _button;  // download / cancel / retry / play (ShowMediaButton)
			Windows::UI::Xaml::Controls::ProgressBar^ _progress;
			Windows::UI::Xaml::Controls::RichTextBlock^ _caption;
		};
	}
}
