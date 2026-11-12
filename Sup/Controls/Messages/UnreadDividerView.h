//
// UnreadDividerView.h
// "N unread messages" above the oldest unread one - WhatsApp 2.16's
// UnreadDividerViewPanel on the dark theme: the arrow at the left, the count
// centred (UnreadDividerPlural), on a faint band the bubble draws. SupRT: a
// call among the messages is the same band, its text without the arrow.
//
// Template in Themes/Messages.xaml. UI thread only.
//

#pragma once

namespace Sup
{
	namespace Controls
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class UnreadDividerView sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			UnreadDividerView();

		internal:
			void Show(Platform::String^ text, bool arrow);

		protected:
			virtual void OnApplyTemplate() override;

		private:
			Platform::String^ _shown;
			bool _arrow;
			Windows::UI::Xaml::Controls::TextBlock^ _text;
			Windows::UI::Xaml::UIElement^ _arrowPart;
		};
	}
}
