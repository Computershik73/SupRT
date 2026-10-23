//
// AllContactsList.xaml.h
// The main page's "all" tab (spec UI §5.2): the phone's address book
// (ViewModels/PhoneContacts) in letter groups, as 2.16's AllPivotItem. It
// loads when the tab is first shown (EnsureLoaded, from the page) and again
// on Resuming while on screen - the address book may have changed meanwhile.
// A refusal or failure shows WhatsApp's ErrorReadingContacts with the reason.
//
// The rows are filled in ContainerContentChanging, not by {Binding}: phase 0
// the name, phase 1 the picture - opened from the contact's thumbnail and
// decoded at its size on the glass; a row recycled before it arrives keeps
// its own (the image's Tag says whose it is). The hardware back key zooms the
// jump list back in (HandleBack). UI thread only.
//

#pragma once

#include "Views\AllContactsList.g.h"

namespace Sup
{
	namespace Views
	{
		public ref class AllContactsList sealed
		{
		public:
			AllContactsList();

		internal:
			// The first time the tab shows: read the address book.
			void EnsureLoaded();
			// The jump list is open: zoom back in and say so (the back key is used).
			bool HandleBack();

		private:
			void Load();
			void Show(Windows::Foundation::Collections::IVector<Platform::Object^>^ people, Platform::String^ error);
			void OnRowChanging(Windows::UI::Xaml::Controls::ListViewBase^ sender,
				Windows::UI::Xaml::Controls::ContainerContentChangingEventArgs^ args);

			bool _requested;  // EnsureLoaded came
			bool _loading;    // a Load is under way
			int _decodeWidth; // the picture's width in physical pixels
			Windows::Foundation::EventRegistrationToken _resumingToken;
			bool _attached;
		};
	}
}
