//
// ContactItem.h
// One person of the contacts tab: a name from the address book and the JID a
// chat with them opens (phase 4). Immutable: the list is made anew when the
// contacts change (ContactListModel), so nothing here notifies.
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

		internal:
			ContactItem(Platform::String^ jid, Platform::String^ name) : _jid(jid), _name(name) {}

		private:
			Platform::String^ _jid;
			Platform::String^ _name;
		};
	}
}
