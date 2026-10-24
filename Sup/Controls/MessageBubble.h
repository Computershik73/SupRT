//
// MessageBubble.h
// One row of the chat (spec UI §6.2): WhatsApp 2.16's MessageBubbleContainer
// and MessageBubble - which columns it takes (incoming the left 75 %, ours
// the right, the divider all), the background (accent / dark accent), the
// tail, the author of a group's first message in a run, the content and the
// footer, its margins from its place in the run (Data/bubblelayout); and
// under it the reactions (Sup's, spec UI §7). Large emoji have no bubble.
//
// The inside is a view per kind (Controls/Messages): the bubble keeps each
// view it has made and swaps one in only when the kind changes - a recycled
// row of the same kind fills the view it has (WhatsApp's MessageViewPanel
// pool, per bubble here: no shared static list of XAML objects).
//
//   <c:MessageBubble Item="{Binding}"/>   (in the list's DataTemplate)
//
// As ChatItemControl: no {Binding} inside, one PropertyChanged("") of the
// item fills it again; "Thumb" and "Progress" go to the view alone. It hears
// its item through a weak reference to itself.
//
// Template in Themes/Messages.xaml; registered in App::App. UI thread only.
//

#pragma once

#include "Controls\MessageFooter.h"
#include "ViewModels\MessageItem.h"

namespace Sup
{
	namespace Controls
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class MessageBubble sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			MessageBubble();

			// A ViewModels::MessageItem (Object: what {Binding} hands over).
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
			// The bubble itself (not the whole row): where a menu stands.
			Windows::UI::Xaml::FrameworkElement^ BubblePart() { return _bubble; }

		protected:
			virtual void OnApplyTemplate() override;

		private:
			static void OnItemChanged(Windows::UI::Xaml::DependencyObject^ target,
				Windows::UI::Xaml::DependencyPropertyChangedEventArgs^ e);
			void Listen(ViewModels::MessageItem^ item);
			void Show();
			void ShowDivider(ViewModels::MessageItem^ item);
			Windows::UI::Xaml::Controls::Control^ ViewFor(sup::data::MessageKind kind);

			ViewModels::MessageItem^ _item;
			Windows::Foundation::EventRegistrationToken _token;
			Windows::UI::Xaml::Controls::Control^ _views[13];  // by sup::data::MessageKind

			Windows::UI::Xaml::Controls::Grid^ _bubble;
			Windows::UI::Xaml::Shapes::Polygon^ _tail;
			Windows::UI::Xaml::Media::CompositeTransform^ _tailTransform;
			Windows::UI::Xaml::Shapes::Rectangle^ _background;
			Windows::UI::Xaml::Controls::TextBlock^ _author;
			Windows::UI::Xaml::Controls::Border^ _content;
			MessageFooter^ _footer;
			Windows::UI::Xaml::Controls::TextBlock^ _reactions;
			Windows::UI::Xaml::Media::Brush^ _incoming;   // the theme's, once per bubble
			Windows::UI::Xaml::Media::Brush^ _outgoing;
			Windows::UI::Xaml::Media::Brush^ _divider;

			static Windows::UI::Xaml::DependencyProperty^ s_itemProperty;
		};
	}
}
