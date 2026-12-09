//
// MainPageTitlePanel.h
// The Metro main page's title (spec UI §5.2): WhatsApp 2.16's
// MainPageTitlePanel over PageTitlePanel - "SUP". 2.16's counts of unread
// chats and missed calls beside it went into the tabs' headers (modern Metro
// §6.1, author's ruling of 2026-11-14: the title keeps only the connection).
//
// After it, Sup's own: what the connection is doing while it is not simply
// there - the wizard's ring and a line in lower case ("connecting...",
// "waiting for network...", "syncing chats..."), shown and gone at once.
// Nothing when connected: the title alone means all is well, as every phone
// app has it. WhatsApp said nothing here and the page looked the same online
// and off.
//
// Its numbers x 0.8: "SUP" 23 -> 18.4 Medium. A plain property, not a
// DependencyProperty: only code sets it.
// The setup wizard shows "SUP" as this line (SetNamed(false), SetRinged(false),
// placed as the main page's), so its title is the main page's to the pixel
// (SetupPage.xaml.h). "SUP" before the line (SetNamed(true)) is no one's now.
//
// The main page shows the line alone (SetNamed(false), the author's ruling
// of 2026-11-14: "SUP" was one line too many): nothing at all when connected.
// Its coming and going then changes the title's height, so the page is
// asked around the change (Reflow) to move the pivot's headers smoothly
// instead of letting them jump. The line itself does not fade: opacity is a
// switch in Metro (modern Metro §5).
//
// Pages built as the main page (NewGroupPage, MediaListPage) show their name
// in the line, without the ring (SetRinged(false)), in the theme's foreground
// as the wizard's "SUP": the same control, so the line and the pivot under it
// stand where the main page's do. The text's line is the
// panel's height either way (the ring's 18 is less).
//
// The template is in Themes/WhatsApp.xaml (implicit style). UI thread only.
//

#pragma once

#include <functional>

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

		internal:
			// "SUP" before the line (the wizard); false: the line alone (the main page).
			void SetNamed(bool named);
			// The ring before the line; false: the text alone, from the line's start.
			void SetRinged(bool ringed);
			// Called with the change that makes the line take room or give it back;
			// the page runs it and moves what is under the title. Unset: just run.
			std::function<void(std::function<void()> change)> Reflow;

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void ShowStatus();
			void ShowName();
			void Change(std::function<void()> change);

			bool _named;
			bool _ringed;
			Windows::UI::Xaml::FrameworkElement^ _name;
			Platform::String^ _status;
			bool _statusShown;
			Windows::UI::Xaml::FrameworkElement^ _statusPanel;
			Windows::UI::Xaml::Controls::ProgressRing^ _ring;
			Windows::UI::Xaml::Controls::TextBlock^ _statusText;
		};
	}
}
