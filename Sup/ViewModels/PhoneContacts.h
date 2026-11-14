//
// PhoneContacts.h
// The phone's address book for the main page's people tab (spec UI §5.2,
// modern Metro §6.1 - its people without WhatsApp, told by their numbers):
// WhatsApp 2.16 read it with Microsoft.Phone.UserData.Contacts; WinRT 8.1
// has ContactManager::RequestStoreAsync -> FindContactsAsync (the "contacts"
// capability of the manifest). Everyone, named, by name as the language
// sorts (CompareStringEx), so the letter groups come out in order.
//
// The tab loads it lazily - when first shown, and again on Resuming - and
// nothing else needs it, so there is no model object to keep: Load runs the
// WinRT chain and calls done on the UI thread (it must be called from it).
// A refusal (the user turned contacts off for Sup) or any other failure
// comes as the exception's message. Thumbnails are references, opened by
// the row that shows them.
//

#pragma once

#include <functional>
#include <string>
#include <vector>

namespace Sup
{
	namespace ViewModels
	{
		// One person of the address book.
		[Windows::UI::Xaml::Data::Bindable]
		public ref class PhoneContactItem sealed
		{
		public:
			property Platform::String^ Name { Platform::String^ get() { return _name; } }
			// nullptr when the contact has no picture.
			property Windows::Storage::Streams::IRandomAccessStreamReference^ Thumbnail
			{
				Windows::Storage::Streams::IRandomAccessStreamReference^ get() { return _thumbnail; }
			}

		internal:
			PhoneContactItem(Platform::String^ name, Windows::Storage::Streams::IRandomAccessStreamReference^ thumbnail,
				const std::vector<std::string> &numbers)
				: _name(name), _thumbnail(thumbnail), Numbers(numbers) {}

			const std::vector<std::string> Numbers;  // as typed in the book, UTF-8

		private:
			Platform::String^ _name;
			Windows::Storage::Streams::IRandomAccessStreamReference^ _thumbnail;
		};

		class PhoneContacts
		{
		public:
			// done(items, nullptr): PhoneContactItem^ by name; done(nullptr, why) on failure.
			static void Load(std::function<void(Windows::Foundation::Collections::IVector<Platform::Object^>^ items,
				Platform::String^ error)> done);
		};
	}
}
