//
// ContactMessageView.h
// A shared contact - modern Metro's band (M3, spec M §6.3): TileWidth wide and
// 64 high on the bubble, the contact's picture square 64 - WhatsApp's default
// one: Sup keeps the vCard's name, not its photo - and the name 17.6 in one
// line. Its "message"
// and "add" buttons under the band need the contact pages (U4) and are left
// out until then.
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
		public ref class ContactMessageView sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			ContactMessageView();

		internal:
			void Show(ViewModels::MessageItem^ item);

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void Fill();

			ViewModels::MessageItem^ _item;
			Windows::UI::Xaml::FrameworkElement^ _band;
			Windows::UI::Xaml::Controls::TextBlock^ _name;
		};
	}
}
