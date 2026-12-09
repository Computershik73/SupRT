//
// UserItemControl.h
// One person in a list (spec UI §5.3): WhatsApp 2.16's UserItemControl over
// ItemControlBase, for the favorites tab and a group's participants - the
// square picture of 68 -> 54.4 on PhoneChromeBrush, 18 -> 14.4 to its right,
// the name SemiLight PhoneFontSizeLarge. WhatsApp's second line is the
// person's status; Sup's contacts have none, so the name stands alone, in the
// middle of the row's height. A participant's corner texts (2.16's "group
// admin" in the accent, "~push name" subtle) stand one under the other in the
// row's top right corner, the name keeping the middle: on one line with the
// name and under it they moved the name off the middle row by row. The
// picture is the item's (ContactItem::AvatarUri, decoded at the square's
// size) over WhatsApp's default; a row whose picture the core was never asked
// for asks as it shows (the chat list's RequestAvatar, once per person).
//
//   <c:UserItemControl Item="{Binding}"/>   (Item: ViewModels::ContactItem)
//
// ContactItem never changes (the list is made anew), so the control fills
// its parts when Item is set and never listens. The style is implicit, in
// Themes/WhatsApp.xaml. Registered (App::App) before any XAML loads.
// UI thread only.
//

#pragma once

namespace Sup
{
	namespace Controls
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class UserItemControl sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			UserItemControl();

			// A ViewModels::ContactItem (Object: what {Binding} hands over).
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
			void Show();

			Windows::UI::Xaml::Controls::TextBlock^ _name;
			Windows::UI::Xaml::Controls::TextBlock^ _upperRight;
			Windows::UI::Xaml::Controls::TextBlock^ _lowerRight;
			Windows::UI::Xaml::Controls::Image^ _picture;
			Platform::String^ _shownUri;  // the picture shown

			static Windows::UI::Xaml::DependencyProperty^ s_itemProperty;
		};
	}
}
