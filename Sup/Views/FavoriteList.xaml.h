//
// FavoriteList.xaml.h
// The favorites tab (spec UI §5.2): WhatsApp 2.16's FavoriteList over the
// app's ContactListModel (WhatsApp's people from sup.db, by name). Until the
// model's first answer: the progress bar. Then, as FavoriteList.cs: under 30
// people one flat list of the model's own vector; 30 and more the letter
// groups (ContactGroups, made anew on each change and language switch) in a
// SemanticZoom. The count under the list is WhatsApp's plural string
// (NumOfFavsPlural through Localizer::GetPlural).
//
// The hardware back key zooms the jump list back in (HandleBack, called by
// the page that holds the tab). The model and the language are heard from
// Loaded to Unloaded. UI thread only.
//

#pragma once

#include "Views\FavoriteList.g.h"

namespace Sup
{
	namespace Views
	{
		public ref class FavoriteList sealed
		{
		public:
			FavoriteList();

		internal:
			// The jump list is open: zoom back in and say so (the back key is used).
			bool HandleBack();

		private:
			void Show();

			int _subscription;          // ContactListModel's, while on screen
			int _languageSubscription;  // Localizer's, while on screen
		};
	}
}
