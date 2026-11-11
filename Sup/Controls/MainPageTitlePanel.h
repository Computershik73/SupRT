//
// MainPageTitlePanel.h
// The Metro main page's title (spec UI §5.2): WhatsApp 2.16's
// MainPageTitlePanel over PageTitlePanel - "SUP" and, while chats are
// not read, the title-msg icon and their count in the accent; after them,
// while calls were missed since the call log was last seen, the title-phone
// icon and their count (voip plan V4) - 12 -> 9.6 apart. 2.16 faded those
// out over 350 ms when the calls tab showed; here they just go.
//
// After them, Sup's own: what the connection is doing while it is not simply
// there - the wizard's ring and a line in lower case ("connecting...",
// "waiting for network...", "syncing chats..."), faded in and out (0.2 s).
// Nothing when connected: the title alone means all is well, as every phone
// app has it. WhatsApp said nothing here and the page looked the same online
// and off.
//
// WhatsApp counted with a query of its own (GetUnreadConversationsCount on
// its worker); here the page sets UnreadChats from ChatListModel, which
// already holds every chat - no query, no thread. Its numbers x 0.8:
// "SUP" 23 -> 18.4 Medium, the icon 20 -> 16 (its alpha in the accent,
// as IconUtils.CreateColorIcon), the count SemiBold 20 -> 16 with 3 -> 2.4
// before it. Plain properties, not DependencyProperties: only code sets them.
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

			// Chats not read; 0 hides the icon and the count.
			property int UnreadChats
			{
				int get() { return _unread; }
				void set(int value);
			}
			// Missed calls not seen; 0 hides their icon and count.
			property int MissedCalls
			{
				int get() { return _missed; }
				void set(int value);
			}
			// The connection's line, with the ring; empty: connected, nothing shown.
			property Platform::String^ Status
			{
				Platform::String^ get() { return _status; }
				void set(Platform::String^ value);
			}

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void Show();
			void ShowStatus(bool animate);

			int _unread;
			int _missed;
			Platform::String^ _status;
			bool _statusShown;
			Windows::UI::Xaml::FrameworkElement^ _icon;
			Windows::UI::Xaml::Controls::TextBlock^ _count;
			Windows::UI::Xaml::FrameworkElement^ _callIcon;
			Windows::UI::Xaml::Controls::TextBlock^ _callCount;
			Windows::UI::Xaml::FrameworkElement^ _statusPanel;
			Windows::UI::Xaml::Controls::ProgressRing^ _ring;
			Windows::UI::Xaml::Controls::TextBlock^ _statusText;
			Windows::UI::Xaml::Media::Animation::Storyboard^ _fade;
		};
	}
}
