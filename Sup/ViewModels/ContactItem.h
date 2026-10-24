//
// ContactItem.h
// One person of the contacts tab: a name from the address book and the JID a
// chat with them opens (phase 4). Immutable: the list is made anew when the
// contacts change (ContactListModel), so nothing here notifies. A group's
// participant (plan U4) also has 2.16's corner texts (UserItemControl):
// "group admin" at the top right, "~push name" at the bottom right.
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

		internal:
			ContactItem(Platform::String^ jid, Platform::String^ name)
				: _jid(jid), _name(name), _upperRight(L""), _lowerRight(L"") {}
			ContactItem(Platform::String^ jid, Platform::String^ name, Platform::String^ upperRight,
				Platform::String^ lowerRight)
				: _jid(jid), _name(name), _upperRight(upperRight), _lowerRight(lowerRight) {}

		private:
			Platform::String^ _jid;
			Platform::String^ _name;
			Platform::String^ _upperRight;
			Platform::String^ _lowerRight;
		};
	}
}
