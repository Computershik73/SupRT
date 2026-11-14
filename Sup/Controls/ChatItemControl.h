//
// ChatItemControl.h
// One row of the chat list (spec UI §5.3): WhatsApp 2.16's ChatItemControl (ItemControlBase + ChatItemControl +
// ChatItemViewModel) - the square picture on PhoneChromeBrush, the name and
// the time over the author or the status icon, the media icon, the preview,
// "muted" and the unread count; its numbers x 0.8 (spec UI §3.1); its PNGs
// (Assets/Wa, from the 2.16 XAP). Against WhatsApp: "pinned" (2.18's icon,
// a Sup feature 2.16 lacks, spec UI §7) beside "muted"; no -12 before the
// texts - WhatsApp's made up for the padding of its RichTextBox, a
// TextBlock has none. The picture is decoded at its size on the glass
// (DecodePixelWidth), not the file's.
//
//   <c:ChatItemControl Item="{Binding}"/>   (in the list's DataTemplate)
//
// ShouldHighlight is WhatsApp's: a chat not read (unread, or marked so),
// muted or not - the author, the preview's icons, "muted", "pinned" and the
// count turn accent then (the accent as text, WaAccentTextBrush: Sup's
// #086458 is nearly black on black), the rest stays PhoneSubtleBrush. Modern
// Metro (§6.1) adds the name's weight: Semibold while not read, else Segoe
// WP Light (the mock-ups' display face, not 2.16's SemiLight); and
// someone typing (ChatItem::Typing) takes the whole preview line, in the
// accent. The name and the preview line slide in as the pivot's two groups
// when the tab changes (Pivot.SlideInAnimationGroup).
//
// The parts are filled from code when the ChatItem says it changed - no
// {Binding} inside the template, as WhatsApp's: one PropertyChanged("") of
// the item redraws the row in one pass. The control listens to its item
// through a weak reference to itself, so an item never keeps a recycled row
// alive; a new Item (the ListView recycles containers) drops the old one. A
// row shown with a picture not asked for yet asks for it (ChatListModel).
//
// The style is implicit, in Themes/WhatsApp.xaml (it needs the Wa* keys).
// Registered explicitly (App::App) before any XAML loads. UI thread only.
//

#pragma once

#include "ViewModels\ChatItem.h"

namespace Sup
{
	namespace Controls
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class ChatItemControl sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			ChatItemControl();

			// A ViewModels::ChatItem (Object: what {Binding} hands over).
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
			// The name's text block: where the chat's title flies from when the
			// row is tapped (ChatPage::OpenFrom). Null before the template.
			Windows::UI::Xaml::Controls::TextBlock^ TitleBlock() { return _title; }
			Windows::UI::Xaml::Controls::Image^ PictureImage() { return _pictureImage; }  // flies with the name

		protected:
			virtual void OnApplyTemplate() override;

		private:
			static void OnItemChanged(Windows::UI::Xaml::DependencyObject^ target,
				Windows::UI::Xaml::DependencyPropertyChangedEventArgs^ e);
			void Listen(ViewModels::ChatItem^ item);
			void Show();
			void ShowPicture(ViewModels::ChatItem^ item);
			void ShowStatus(ViewModels::ChatItem^ item);
			void ShowMedia(ViewModels::ChatItem^ item, Windows::UI::Xaml::Media::Brush^ subtitle);

			ViewModels::ChatItem^ _item;  // listened to
			Windows::Foundation::EventRegistrationToken _token;
			Platform::String^ _picture;   // what PART_Picture shows now
			const wchar_t *_statusPath;   // what the status and media icons show now:
			const wchar_t *_mediaPath;    // set again only when it changes (no reload, no flicker)

			Windows::UI::Xaml::Controls::Image^ _pictureImage;
			int _decodeWidth;             // PART_Picture's width in physical pixels
			Windows::UI::Xaml::Controls::TextBlock^ _title;
			Windows::UI::Xaml::Controls::TextBlock^ _time;
			Windows::UI::Xaml::Controls::TextBlock^ _sender;
			Windows::UI::Xaml::FrameworkElement^ _status;
			Windows::UI::Xaml::Controls::BitmapIcon^ _statusIcon;
			Windows::UI::Xaml::Controls::Image^ _statusImage;
			Windows::UI::Xaml::FrameworkElement^ _media;
			Windows::UI::Xaml::Controls::BitmapIcon^ _mediaIcon;
			Windows::UI::Xaml::Controls::Image^ _mediaImage;
			Windows::UI::Xaml::Controls::TextBlock^ _preview;
			Windows::UI::Xaml::Controls::BitmapIcon^ _muted;
			Windows::UI::Xaml::Controls::BitmapIcon^ _pinned;
			Windows::UI::Xaml::Controls::TextBlock^ _unread;

			static Windows::UI::Xaml::DependencyProperty^ s_itemProperty;
		};
	}
}
