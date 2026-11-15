//
// ContactItem.h
// One person of the contacts tab: a name from the address book and the JID a
// chat with them opens (phase 4). Immutable: the list is made anew when the
// contacts change (ContactListModel), so nothing here notifies. A group's
// participant (plan U4) also has 2.16's corner texts (UserItemControl):
// "group admin" and "~push name", both in the row's top right corner, and
// their picture: its file's URI ("" none) and whether the core was asked for
// it (not yet - the row asks when it shows, UserItemControl).
//

#pragma once

namespace Sup
{
	namespace ViewModels
	{
		[Windows::UI::Xaml::Data::Bindable]
		public ref class ContactItem sealed
		{
		public:
			property Platform::String^ Jid { Platform::String^ get() { return _jid; } }
			property Platform::String^ Name { Platform::String^ get() { return _name; } }
			property Platform::String^ UpperRight { Platform::String^ get() { return _upperRight; } }
			property Platform::String^ LowerRight { Platform::String^ get() { return _lowerRight; } }
			property Platform::String^ AvatarUri { Platform::String^ get() { return _avatarUri; } }
			property bool AvatarKnown { bool get() { return _avatarKnown; } }

		internal:
			ContactItem(Platform::String^ jid, Platform::String^ name)
				: _jid(jid), _name(name), _upperRight(L""), _lowerRight(L""), _avatarUri(L""), _avatarKnown(true) {}
			ContactItem(Platform::String^ jid, Platform::String^ name, Platform::String^ upperRight,
				Platform::String^ lowerRight, Platform::String^ avatarUri, bool avatarKnown)
				: _jid(jid), _name(name), _upperRight(upperRight), _lowerRight(lowerRight),
				  _avatarUri(avatarUri != nullptr ? avatarUri : L""), _avatarKnown(avatarKnown) {}

			// The same row to the eye: a list keeps it in place (ChatInfoPage).
			bool Same(ContactItem^ o)
			{
				return o != nullptr && _jid == o->_jid && _name == o->_name && _upperRight == o->_upperRight
					&& _lowerRight == o->_lowerRight && _avatarUri == o->_avatarUri && _avatarKnown == o->_avatarKnown;
			}

		private:
			Platform::String^ _jid;
			Platform::String^ _name;
			Platform::String^ _upperRight;
			Platform::String^ _lowerRight;
			Platform::String^ _avatarUri;
			bool _avatarKnown;
		};
	}
}
