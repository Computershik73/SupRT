//
// NewGroupPage.xaml.h
// A new group (UI spec §5.8, 2.16's GroupCreationPage and its participant
// picker on one page): the subject and the WhatsApp contacts ticked in the
// phone's multiple-selection list. "Create" sends CreateGroup (protocol 16)
// and waits - the core answers once WhatsApp made it - then opens the new
// group's chat (App::ShowChat, the main page under it); a failure says
// 2.16's GroupCreateFail and keeps the page as it was. 2.16's group icon
// on creation is left out: the icon is the info page's later.
//
// Not cached. UI thread only.
//

#pragma once

#include "Pages\NewGroupPage.g.h"

namespace Sup
{
	namespace Pages
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class NewGroupPage sealed
		{
		public:
			NewGroupPage();

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;
			virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			void OnChanged(Platform::Object^ sender, Windows::UI::Xaml::Controls::TextChangedEventArgs^ e);
			void OnSelectionChanged(Platform::Object^ sender, Windows::UI::Xaml::Controls::SelectionChangedEventArgs^ e);
			void OnCreateClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void UpdateCreate();

			bool _busy;
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
