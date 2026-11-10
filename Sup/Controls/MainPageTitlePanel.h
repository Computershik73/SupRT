//
// MainPageTitlePanel.h
// The Metro main page's title (spec UI §5.2): WhatsApp 2.16's
// MainPageTitlePanel over PageTitlePanel - "WHATSAPP" and, while chats are
// not read, the title-msg icon and their count in the accent; after them,
// while calls were missed since the call log was last seen, the title-phone
// icon and their count (voip plan V4) - 12 -> 9.6 apart. 2.16 faded those
// out over 350 ms when the calls tab showed; here they just go.
//
// WhatsApp counted with a query of its own (GetUnreadConversationsCount on
// its worker); here the page sets UnreadChats from ChatListModel, which
// already holds every chat - no query, no thread. Its numbers x 0.8:
// "WHATSAPP" 23 -> 18.4 Medium, the icon 20 -> 16 (its alpha in the accent,
// as IconUtils.CreateColorIcon), the count SemiBold 20 -> 16 with 3 -> 2.4
// before it. A plain property, not a DependencyProperty: only code sets it.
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

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void Show();

			int _unread;
			int _missed;
			Windows::UI::Xaml::FrameworkElement^ _icon;
			Windows::UI::Xaml::Controls::TextBlock^ _count;
			Windows::UI::Xaml::FrameworkElement^ _callIcon;
			Windows::UI::Xaml::Controls::TextBlock^ _callCount;
		};
	}
}
