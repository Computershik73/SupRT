//
// ContactGroups.h
// Letter groups for the favorites and all tabs (spec UI §5.2): WhatsApp
// 2.16's CharGroupingFromSystem - the system's own grouping of the
// interface language (Microsoft.Phone.Globalization.SortedLocaleGrouping
// there, Windows.Globalization.Collation.CharacterGroupings here: the same
// alphabets, the same "#" and "..." groups). A name the system puts in no
// letter group - an empty label or "..." - goes to the globe, "🌐", last,
// as CharGroupingFromSystem.GetGroupingKey returns it.
//
// Every group of the alphabet is made, the empty ones too: the zoomed-out
// jump list shows the whole alphabet and JumpListItemBackgroundConverter
// greys the empty letters by their count; the zoomed-in list hides them
// (GroupStyle.HidesIfEmpty). The alphabet is the interface language's
// (CharacterGroupings follows ApplicationLanguages, which Localizer sets).
//
// UI thread only (made where the list is shown, from the model's vector).
//

#pragma once

#include <functional>

namespace Sup
{
	namespace ViewModels
	{
		// One letter: its label and its people, in the order of the source.
		[Windows::UI::Xaml::Data::Bindable]
		public ref class ContactGroup sealed
		{
		public:
			property Platform::String^ Key { Platform::String^ get() { return _key; } }
			// Beside the letter's tile: "" for a letter; the people tab's group of
			// the address book without WhatsApp says what it is.
			property Platform::String^ Title { Platform::String^ get() { return _title; } }
			property Windows::Foundation::Collections::IVector<Platform::Object^>^ Items
			{
				Windows::Foundation::Collections::IVector<Platform::Object^>^ get() { return _items; }
			}

		internal:
			ContactGroup(Platform::String^ key, Platform::String^ title = L"");

		private:
			Platform::String^ _key;
			Platform::String^ _title;
			Platform::Collections::Vector<Platform::Object^>^ _items;
		};

		class ContactGroups
		{
		public:
			// ContactGroup^ for every letter of the alphabet, then the globe;
			// nameOf gives an item's name.
			static Windows::Foundation::Collections::IVector<Platform::Object^>^ Group(
				Windows::Foundation::Collections::IVector<Platform::Object^>^ items,
				std::function<Platform::String^(Platform::Object^)> nameOf);
		};
	}
}
