//
// CallHistoryList.xaml.h
// The main page's calls tab (voip plan V4): CallLogModel's rows as 2.16's
// CallHistoryList shows them. A row opens the chat with that person - 2.16
// opened the contact's info on its calls tab, and Sup has no info page yet
// (U4); its round button calls them back. With calls off (the core in supd,
// voip spec §3.7) the log is still shown - supd writes the missed ones - and
// the button does nothing.
//
// Bound to the model while on screen (Loaded to Unloaded). UI thread only.
//

#pragma once

#include "Views\CallHistoryList.g.h"

namespace Sup
{
	namespace Views
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class CallHistoryList sealed
		{
		public:
			CallHistoryList();

		private:
			void OnItemClick(Platform::Object^ sender, Windows::UI::Xaml::Controls::ItemClickEventArgs^ e);
			void OnCall(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void ShowEmpty();

			int _subscription;
		};
	}
}
