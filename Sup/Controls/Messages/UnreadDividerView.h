//
// UnreadDividerView.h
// "N unread messages" above the oldest unread one (2.16's UnreadDividerPlural)
// and a call among the messages - modern Metro's line across the feed (the
// artifact's ".sysl"): the text centred between two short lines, a call's
// glyph before it; no band, no bubble.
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
			// icon: an ms-appx URI of a glyph (BitmapIcon), nullptr none.
			void Show(Platform::String^ text, Platform::String^ icon);

		protected:
			virtual void OnApplyTemplate() override;

		private:
			Platform::String^ _shown;
			Platform::String^ _icon;
			Windows::UI::Xaml::Controls::TextBlock^ _text;
			Windows::UI::Xaml::Controls::BitmapIcon^ _iconPart;
		};
	}
}
