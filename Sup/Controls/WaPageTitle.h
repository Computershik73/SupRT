//
// WaPageTitle.h
// The title of a page without a pivot (spec UI §5.1): WhatsApp 2.16's
// PageTitlePanel without its zoom modes - WhatsApp needed them because
// Silverlight saw every screen 480 wide (spec UI §3.1); WinRT sizes it.
// The small title over either the large one or a subtitle, never both
// (PageTitlePanel.OnLargeTitleChanged / OnSubtitleChanged: the large one
// shows only while there is no subtitle, the subtitle only while there is
// no large one). Since 2026-11-29 every such page's title is the main page's
// pivot header without its connection's line (the user's ask): the large one
// alone, Segoe WP Light 32, where the pivot's headers stand (Themes/WhatsApp.xaml);
// no page gives a small one any more ("SUP" went). 2.16's were Medium 18.4 over
// SemiLight 43.2. The subtitle stays PhoneTextSubtleStyle at 22 -> 17.6.
//
// The texts show as given: WhatsApp upper-cased the small title and
// lower-cased the large one inside the control; here the page passes them
// already in their case (Localizer::GetLower, the language's rules), so a
// switch of language is the page's to redo. Plain properties: only the page
// sets them, from XAML or code. The template is in Themes/WhatsApp.xaml.
// UI thread only.
//

#pragma once

namespace Sup
{
	namespace Controls
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class WaPageTitle sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			WaPageTitle();

			property Platform::String^ SmallTitle
			{
				Platform::String^ get() { return _small; }
				void set(Platform::String^ value) { _small = value; Show(); }
			}
			property Platform::String^ LargeTitle
			{
				Platform::String^ get() { return _large; }
				void set(Platform::String^ value) { _large = value; Show(); }
			}
			property Platform::String^ Subtitle
			{
				Platform::String^ get() { return _subtitle; }
				void set(Platform::String^ value) { _subtitle = value; Show(); }
			}

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void Show();

			Platform::String^ _small;
			Platform::String^ _large;
			Platform::String^ _subtitle;
			Windows::UI::Xaml::Controls::TextBlock^ _smallBlock;
			Windows::UI::Xaml::Controls::TextBlock^ _largeBlock;
			Windows::UI::Xaml::Controls::TextBlock^ _subtitleBlock;
		};
	}
}
