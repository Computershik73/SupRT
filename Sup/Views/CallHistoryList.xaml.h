//
// CallHistoryList.xaml.h
// The main page's calls tab (voip plan V4): CallLogModel's rows as 2.16's
// CallHistoryList shows them. A row opens its group in place (modern Metro
// §6.2): the model inserts its panel (CallLogModel::Open) and takes it out
// again (Remove), and the list's default AddDeleteThemeTransition shows both,
// moving the rows around it (the spec and the mock-up: system motion, the
// height never animated - a clip unrolling it by hand stood here before).
// The panel: each call, then "message" (the
// chat) and "video call"; the row's round button calls them back. With calls off (the core in supd,
// voip spec §3.7) the log is still shown - supd writes the missed ones - and
// the button does nothing.
//
// Bound to the model while on screen (Loaded to Unloaded). UI thread only.
//

#pragma once

#include <functional>

#include "Views\CallHistoryList.g.h"

namespace Sup
{
	namespace Views
	{
		// The list's three kinds of row (ViewModels/CallLogItem.h), each its template.
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class CallRowTemplateSelector sealed : Windows::UI::Xaml::Controls::DataTemplateSelector
		{
		public:
			property Windows::UI::Xaml::DataTemplate^ Group;
			property Windows::UI::Xaml::DataTemplate^ Panel;

		protected:
			virtual Windows::UI::Xaml::DataTemplate^ SelectTemplateCore(Platform::Object^ item) override;
			virtual Windows::UI::Xaml::DataTemplate^ SelectTemplateCore(Platform::Object^ item,
				Windows::UI::Xaml::DependencyObject^ container) override;
		};

		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class CallHistoryList sealed
		{
		public:
			CallHistoryList();

		private:
			void OnItemClick(Platform::Object^ sender, Windows::UI::Xaml::Controls::ItemClickEventArgs^ e);
			void OnCall(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnWrite(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnVideo(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnPanelPressed(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void ShowEmpty();

			int _subscription;
		};
	}
}
