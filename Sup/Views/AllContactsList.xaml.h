//
// AllContactsList.xaml.h
// The main page's "all" tab (spec UI §5.2): the phone's address book
// (ViewModels/PhoneContacts) in letter groups, as 2.16's AllPivotItem. It
// reads the book when the tab is first shown (EnsureLoaded, from the page)
// and after a resume - at once if the tab is on screen (the page's
// SetOnScreen test), else when it is next shown: Data/reloadgate says when,
// since a cached page resumes on every screen unlock. A refusal or failure
// shows WhatsApp's ErrorReadingContacts with the reason; an empty book says
// so (SupMainNoPhoneContacts - WhatsApp left the tab blank, which read as
// still loading; the emulator's book is empty). The last answer is
// kept, so a language switch groups it again by the new alphabet and
// re-words the error without reading the book.
//
// The rows are filled in ContainerContentChanging, not by {Binding}: phase 0
// the name, phase 1 the picture - opened from the contact's thumbnail and
// decoded at its size on the glass; a row recycled before it arrives keeps
// its own (the image's Tag says whose it is). The hardware back key zooms the
// jump list back in (HandleBack). UI thread only.
//

#pragma once

#include <functional>

#include "Data\reloadgate.h"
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
			// The tab came on screen: read the address book if it is due.
			void EnsureLoaded();
			// Whether the tab is the one on screen (asked on Resuming).
			void SetOnScreen(std::function<bool()> onScreen) { _onScreen = onScreen; }
			// The jump list is open: zoom back in and say so (the back key is used).
			bool HandleBack();

		private:
			void Load();
			void Show(Windows::Foundation::Collections::IVector<Platform::Object^>^ people, Platform::String^ error);
			void OnRowChanging(Windows::UI::Xaml::Controls::ListViewBase^ sender,
				Windows::UI::Xaml::Controls::ContainerContentChangingEventArgs^ args);

			sup::data::ReloadGate _gate;
			std::function<bool()> _onScreen;
			Windows::Foundation::Collections::IVector<Platform::Object^>^ _people;  // the last answer
			Platform::String^ _error;                                              // or its failure
			bool _answered;   // a Load came back at least once
			int _languageSubscription;  // Localizer's, while on screen
			bool _loading;    // a Load is under way
			int _decodeWidth; // the picture's width in physical pixels
			Windows::Foundation::EventRegistrationToken _resumingToken;
			bool _attached;
		};
	}
}
