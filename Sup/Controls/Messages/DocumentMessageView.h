//
// DocumentMessageView.h
// A document - WhatsApp 2.16's DocumentMessageViewPanel: a band the bubble's
// content width wide and 44.8 high (56 x 0.8) on the panel's white, with the
// type's icon (PDF, Word, PowerPoint, Excel, else a page: GetDocumentTypeIcon
// by the file's extension), the name in one line and the round download
// button while the file is not on the phone. Under it, at the left of the
// footer's line, what WhatsApp's footer showed there (FooterInfoStr): the
// type and the size, "PDF • 1.2 MB" - Sup does not know the page count.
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
