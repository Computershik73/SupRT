//
// MainPageTitlePanel.h
// The Metro main page's title (spec UI §5.2): WhatsApp 2.16's
// MainPageTitlePanel over PageTitlePanel - "WHATSAPP" and, while chats are
// not read, the title-msg icon and their count in the accent. WhatsApp also
// showed the missed calls (title-phone.png); there are no calls in Sup
// (spec UI §13, В3), so neither part is here.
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

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void Show();

			int _unread;
			Windows::UI::Xaml::FrameworkElement^ _icon;
			Windows::UI::Xaml::Controls::TextBlock^ _count;
		};
	}
}
