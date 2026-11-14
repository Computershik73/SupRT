//
// LocationMessageView.h
// A place - modern Metro's band (M3, spec M §6.3): TileWidth wide and 64 high
// on the bubble, WhatsApp's location picture on a square 64 (the accent; a
// shade on ours), the place's name in one line. WhatsApp drew a Bing map from
// the coordinates; Sup's rows carry the name or the address, not the
// coordinates, so there is no map to show. The name keeps the footer's width
// free at its end (the footer lies on its line, as the address's
// ReservedEndSpace did).
//
// A tap asks the phone's maps for the name (bingmaps:?q=).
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
		public ref class LocationMessageView sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			LocationMessageView();

		internal:
			void Show(ViewModels::MessageItem^ item, double footerWidth);

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void Fill();
			void OnClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);

			ViewModels::MessageItem^ _item;
			double _footerWidth;
			Windows::UI::Xaml::FrameworkElement^ _root;
			Windows::UI::Xaml::Shapes::Shape^ _square;
			Windows::UI::Xaml::Controls::TextBlock^ _name;
		};
	}
}
