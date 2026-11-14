//
// ChatItem.h
// One row of the chat list (spec §7.3): what ChatItemControl shows, as text
// ready for the screen. It keeps the ChatRow it was made from, so the texts
// that depend on the moment - the language, what "today" is - are made again
// from it without a query (Refresh).
//
// Made and changed on the UI thread only: the texts come from the Localizer
// and DateTimeFormatter in the language of the moment, both UI-thread
// services (spec §7.3 says why the conversion is not on the Reader). A
// change raises PropertyChanged("") once, not per property: the control
// re-fills all its parts from code anyway (no {Binding}, as WhatsApp's).
//

#pragma once

#include <stdint.h>

#include "Data\rows.h"

namespace Sup
{
	namespace ViewModels
	{
		[Windows::UI::Xaml::Data::Bindable]
		public ref class ChatItem sealed : Windows::UI::Xaml::Data::INotifyPropertyChanged
		{
		public:
			virtual event Windows::UI::Xaml::Data::PropertyChangedEventHandler^ PropertyChanged;

			property Platform::String^ Jid { Platform::String^ get() { return _jid; } }
			property Platform::String^ Title { Platform::String^ get() { return _title; } }
			// "Name: " - a group's author of someone else's last message; "" otherwise.
			property Platform::String^ Sender { Platform::String^ get() { return _sender; } }
			property Platform::String^ Preview { Platform::String^ get() { return _preview; } }
			// sup::data::PreviewIcon and MicColor: the small icon before the preview.
			property int PreviewIcon { int get() { return _previewIcon; } }
			property int MicColor { int get() { return _micColor; } }
			property Platform::String^ Time { Platform::String^ get() { return _time; } }
			// "typing..." / "<name> is recording audio..." while someone does
			// (ChatListModel's Presence); nullptr otherwise. Kept across Fill.
			property Platform::String^ Typing { Platform::String^ get() { return _typing; } }
			// Unread messages; 0 also when only marked unread (HasUnread).
			property int Unread { int get() { return _row.unread > 0 ? _row.unread : 0; } }
			property bool HasUnread { bool get() { return _row.unread != 0; } }
			property bool Pinned { bool get() { return _row.pinned; } }
			property bool Muted { bool get() { return _muted; } }
			property bool IsGroup { bool get() { return _row.kind == sup::data::ChatKind::Group; } }
			property bool LastFromMe { bool get() { return _row.hasLast && _row.lastFromMe; } }
			// WhatsApp's ShowStatusIcon: our last message, not deleted for everyone.
			property bool HasTicks
			{
				bool get() { return _row.hasLast && _row.lastFromMe && !_row.lastIsCall && !(_row.lastFlags & sup::data::kRevoked); }
			}
			// The chat's picture (ms-appdata URI) or ""; known: asked already, a
			// picture or none - a row without one asks once (ChatListModel).
			property Platform::String^ AvatarUri { Platform::String^ get() { return _avatarUri; } }
			property bool AvatarKnown { bool get() { return _row.avatarKnown; } }
			// For {Binding} in the pinned chats' tiles (ChatListPanel): the
			// picture or WhatsApp's default for the kind of chat, the count as text
			// and whether it shows.
			property Platform::String^ PictureUri
			{
				Platform::String^ get()
				{
					return !_avatarUri->IsEmpty() ? _avatarUri
						: IsGroup ? L"ms-appx:///Assets/Wa/default-group-icon.png" : L"ms-appx:///Assets/Wa/default-contact-icon.png";
				}
			}
			property Platform::String^ UnreadText { Platform::String^ get() { return Unread > 0 ? Unread.ToString() : L""; } }
			property Windows::UI::Xaml::Visibility UnreadVisibility
			{
				Windows::UI::Xaml::Visibility get()
				{
					return Unread > 0 ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
				}
			}
			// sup::data::MsgStatus, 0-5.
			property int LastStatus { int get() { return static_cast<int>(_row.lastStatus); } }

		internal:
			ChatItem();
			int64_t Id() const { return _row.id; }
			const sup::data::ChatRow &Row() const { return _row; }
			// A new row from sup.db: keeps it and makes the texts.
			void Fill(const sup::data::ChatRow &row);
			// The texts again from the kept row (a language switch, a new day);
			// raises PropertyChanged only when one of them changed.
			void Refresh();
			// Raises PropertyChanged only when the text changed.
			void SetTyping(Platform::String^ text);

		private:
			bool MakeTexts();
			void Changed();

			sup::data::ChatRow _row;
			Platform::String^ _jid;
			Platform::String^ _title;
			Platform::String^ _sender;
			Platform::String^ _preview;
			Platform::String^ _time;
			Platform::String^ _typing;
			Platform::String^ _avatarUri;
			bool _muted;
			int _previewIcon;
			int _micColor;
		};
	}
}
