//
// ContactListPanel.xaml.h
// The contacts tab, shared by the Zune and Metro views: a ListView over the
// app's ContactListModel, "no contacts" once it has loaded and found none.
// The model is heard from Loaded to Unloaded. UI thread only.
//

#pragma once

#include "Views\ContactListPanel.g.h"

namespace Sup
{
	namespace Views
	{
		public ref class ContactListPanel sealed
		{
		public:
			ContactListPanel();

		private:
			void ShowEmpty();

			int _subscription;  // ContactListModel's, while on screen
		};
	}
}
