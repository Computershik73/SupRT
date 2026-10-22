//
// ChatItemControl.h
// One row of the chat list (spec §8.5), the same in the Zune and Metro views:
// WhatsApp 2.18's ChatItemControl (ItemControlBase.cs + ChatItemControl.cs)
// laid out as there - the square picture, the name and the time over the
// ticks or the author, the preview, "muted", "pinned" and the unread count.
// Silverlight's sizes are taken times 0.8: SDK 8.1's own theme sizes are
// Silverlight's times 0.8 (PhoneFontSizeLarge 32 -> TextStyleExtraLargeFontSize
// 25.5, PhoneFontSizeNormal 20 -> TextStyleMediumFontSize 16; spec §8.2).
//
//   <c:ChatItemControl Item="{Binding}"/>   (in the list's DataTemplate)
//
// The parts are filled from code when the ChatItem says it changed - no
// {Binding} inside the template, as WhatsApp's: one PropertyChanged("") of
// the item redraws the row in one pass. The control listens to its item
// through a weak reference to itself, so an item never keeps a recycled row
// alive; a new Item (the ListView recycles containers) drops the old one.
//
// The ticks are Paths whose geometry is built here for each row: WinRT
// cannot share one Geometry between Paths (a resource Geometry used twice
// throws), and three polylines are cheaper than an image per status.
//
// Registered explicitly (App::App) before any XAML loads. UI thread only.
//

#pragma once

#include "ViewModels\ChatItem.h"

namespace Sup
{
	namespace Controls
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class ChatItemControl sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			ChatItemControl();

			// A ViewModels::ChatItem (Object: what {Binding} hands over).
			property Platform::Object^ Item
			{
				Platform::Object^ get();
				void set(Platform::Object^ value);
			}
			static property Windows::UI::Xaml::DependencyProperty^ ItemProperty
			{
				Windows::UI::Xaml::DependencyProperty^ get() { return s_itemProperty; }
			}

		internal:
			static void Register();

		protected:
			virtual void OnApplyTemplate() override;

		private:
			static void OnItemChanged(Windows::UI::Xaml::DependencyObject^ target,
				Windows::UI::Xaml::DependencyPropertyChangedEventArgs^ e);
			void Listen(ViewModels::ChatItem^ item);
			void Show();
			void ShowTicks(ViewModels::ChatItem^ item);

			ViewModels::ChatItem^ _item;  // listened to
			Windows::Foundation::EventRegistrationToken _token;
			int _tickStatus;              // what _tick draws now; -1 none

			Windows::UI::Xaml::Controls::TextBlock^ _avatar;
			Windows::UI::Xaml::Controls::TextBlock^ _title;
			Windows::UI::Xaml::Controls::TextBlock^ _time;
			Windows::UI::Xaml::Controls::TextBlock^ _sender;
			Windows::UI::Xaml::Shapes::Path^ _tick;
			Windows::UI::Xaml::Controls::TextBlock^ _error;
			Windows::UI::Xaml::Controls::TextBlock^ _preview;
			Windows::UI::Xaml::Controls::TextBlock^ _muted;
			Windows::UI::Xaml::Controls::TextBlock^ _pinned;
			Windows::UI::Xaml::Controls::TextBlock^ _unread;

			static Windows::UI::Xaml::DependencyProperty^ s_itemProperty;
		};
	}
}
