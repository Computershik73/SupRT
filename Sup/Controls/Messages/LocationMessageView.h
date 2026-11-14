//
// LocationMessageView.h
// A place - WhatsApp 2.16's LocationMessageViewPanel: the map area the
// bubble's content width wide and 160/340 of it high on the panel's white,
// then the place's name at 20.8 (26 x 0.8) in one line. WhatsApp drew a Bing
// map there from the coordinates; Sup's rows carry the name or the address,
// not the coordinates, so the area shows WhatsApp's own location picture
// (location_wp.png, 59 x 0.8) instead. The name keeps the footer's width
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
