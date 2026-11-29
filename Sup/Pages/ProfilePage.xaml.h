//
// ProfilePage.xaml.h
// Our own profile (UI spec §5.8, 2.16's ProfilePage; modern Metro §6.9): the
// info page's hero - the picture across the page, 0.704 of its width high, the
// name in Light 40 over it - and the name others see and the about as fields
// "label over value". The core keeps none of it in sup.db: the page asks
// FetchProfile for our JID (State.me without its device, as the core names us)
// and shows its Profile: at once with what the core keeps, again with the
// server's answer - a field being edited keeps the typing. A tap on a field
// edits it in place (its box where it was, no page of its own); Enter or
// leaving the box sends what changed (UpdateProfile) and shows it at once; the
// core answers with Profile again, failed or not. WhatsApp takes no empty
// name: an emptied box keeps the old one.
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
			void ShowLabels();
			void Show(const sup::wire::Profile &profile);
			void ShowTexts();
			void Edit(Windows::UI::Xaml::Controls::Button^ field, Windows::UI::Xaml::Controls::TextBox^ box,
				const std::string &value);
			void Commit(Windows::UI::Xaml::Controls::TextBox^ box);
			void OnSized(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
			void OnNameClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnAboutClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnBoxKey(Platform::Object^ sender, Windows::UI::Xaml::Input::KeyRoutedEventArgs^ e);
			void OnBoxLostFocus(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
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
