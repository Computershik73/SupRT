//
// DocumentMessageView.h
// A document - WhatsApp 2.16's DocumentMessageViewPanel as modern Metro's band
// (M3, spec M §6.3): TileWidth wide and 64 high on the bubble, the type's icon
// (PDF, Word, PowerPoint, Excel, else a page: GetDocumentTypeIcon by the
// file's extension) on a square 64 (the accent; a shade on ours), the name in
// one line and under it what WhatsApp's footer showed (FooterInfoStr): the
// type and the size, "PDF • 1.2 MB" - Sup does not know the page count; the
// round download button while the file is not on the phone.
// WhatsApp's document thumbnails are left out: the core keeps none.
//
// A tap opens the file with the phone's app, or downloads it.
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
		public ref class DocumentMessageView sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			DocumentMessageView();

		internal:
			void Show(ViewModels::MessageItem^ item);
			void ShowProgress();

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void Fill();
			void OnClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);

			ViewModels::MessageItem^ _item;
			Windows::UI::Xaml::FrameworkElement^ _band;
			Windows::UI::Xaml::Controls::Image^ _icon;
			Windows::UI::Xaml::Controls::TextBlock^ _name;
			Windows::UI::Xaml::FrameworkElement^ _button;
			Windows::UI::Xaml::Controls::ProgressBar^ _progress;
			Windows::UI::Xaml::Controls::TextBlock^ _info;
			Windows::UI::Xaml::Shapes::Shape^ _square;
			Windows::UI::Xaml::Shapes::Shape^ _ring;
			Windows::UI::Xaml::Controls::IconElement^ _ringIcon;
			const wchar_t *_iconUri;
		};
	}
}
