//
// CallHistoryList.xaml.h
// The main page's calls tab (voip plan V4): CallLogModel's rows as 2.16's
// CallHistoryList shows them. A row opens its group in place (modern Metro
// §6.2): the model inserts its panel (CallLogModel::Open), and the view
// unrolls it from the top - a clip scaled 0 -> 1 over 350 ms, ExponentialEase
// 6 out, as the design's mock-up grew its max-height - while the list's
// RepositionThemeTransition moves the rows under it; a second tap rolls it up
// (250 ms, ease in) and only then takes it out, the rows following. A tap on
// another group does both at once: its panel unrolls while the old one rolls
// up and goes (CallLogModel keeps both until then) - taken out at once, it
// just vanished. The
// height itself is never animated (UI thread, it stutters on a 520). The
// clip exists only while it moves: a RectangleGeometry left behind would cut
// a recycled panel to nothing. The panel: each call, then "message" (the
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
			// A panel's element on screen, or nullptr (not realized).
			Windows::UI::Xaml::FrameworkElement^ PanelElement(Platform::Object^ panel);
			// Moves the panel's clip from `from` to `to` (scale of its height), then done.
			void Roll(Windows::UI::Xaml::FrameworkElement^ element, bool open, std::function<void()> done);

			int _subscription;
			int _rolling;  // rolls on their way: taps wait for them
		};
	}
}
