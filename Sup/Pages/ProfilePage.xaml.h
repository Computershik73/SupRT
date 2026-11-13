//
// ProfilePage.xaml.h
// Our own profile (UI spec §5.8, 2.16's ProfilePage): the picture, the name
// others see and the status. The core keeps none of it in sup.db: the page
// asks FetchProfile for our JID (State.me without its device, as the core
// names us) and fills the boxes from its Profile: at once with what the core
// keeps, again with the server's answer - a box the user changed meanwhile
// keeps the typing. Save sends only
// what changed (UpdateProfile) and goes back; the core answers with Profile
// again, failed or not.
//
// The picture goes through the phone's picker (PickerContinuation's
// ProfilePhoto): the app leaves and comes back activated, the page may be
// gone by then, so the picked file goes from there to CropPage (its square is
// chosen and sent with UpdateProfile).
//
// Not cached. UI thread only.
//

#pragma once

#include <string>

#include "Pages\ProfilePage.g.h"
#include "Views\ProfilePhoto.xaml.h"
#include "wire\protocol.h"

namespace Sup
{
	namespace Pages
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class ProfilePage sealed
		{
		public:
			ProfilePage();

		private:
			void Attach();
			void Detach();
			void ShowTitle();
			void Show(const sup::wire::Profile &profile);
			void OnSaveClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnPhotoClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnRemovePhotoClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);

			std::string _jid;     // ours, as the core's Profile names it
			std::string _name;    // as the core last said
			std::string _about;
			int _profileSubscription;
			int _languageSubscription;
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
