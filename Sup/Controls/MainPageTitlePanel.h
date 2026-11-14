//
// MainPageTitlePanel.h
// The Metro main page's title (spec UI §5.2): WhatsApp 2.16's
// MainPageTitlePanel over PageTitlePanel - "SUP". 2.16's counts of unread
// chats and missed calls beside it went into the tabs' headers (modern Metro
// §6.1, author's ruling of 2026-11-14: the title keeps only the connection).
//
// After it, Sup's own: what the connection is doing while it is not simply
// there - the wizard's ring and a line in lower case ("connecting...",
// "waiting for network...", "syncing chats..."), faded in and out (0.2 s).
// Nothing when connected: the title alone means all is well, as every phone
// app has it. WhatsApp said nothing here and the page looked the same online
// and off.
//
// Its numbers x 0.8: "SUP" 23 -> 18.4 Medium. A plain property, not a
// DependencyProperty: only code sets it.
// The setup wizard shows the same control bare, so its title is the main
// page's to the pixel (SetupPage.xaml.h).
//
// The template is in Themes/WhatsApp.xaml (implicit style). UI thread only.
//

#pragma once

namespace Sup
{
	namespace Controls
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class MainPageTitlePanel sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			MainPageTitlePanel();

			// The connection's line, with the ring; empty: connected, nothing shown.
			property Platform::String^ Status
			{
				Platform::String^ get() { return _status; }
				void set(Platform::String^ value);
			}

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void ShowStatus(bool animate);

			Platform::String^ _status;
			bool _statusShown;
			Windows::UI::Xaml::FrameworkElement^ _statusPanel;
			Windows::UI::Xaml::Controls::ProgressRing^ _ring;
			Windows::UI::Xaml::Controls::TextBlock^ _statusText;
			Windows::UI::Xaml::Media::Animation::Storyboard^ _fade;
		};
	}
}
