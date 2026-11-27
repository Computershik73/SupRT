//
// DayPicker.xaml.h
// The chat's day picker (the user, 2026-11-23, from the phone's own jump
// lists): a tap on a day's title shows the chat's months over the chat as
// Settings' jump list does - wide tiles, oldest at the top as in the feed -
// and a month tapped opens in place into its days as square tiles, four to a
// row, as Start's alphabet does; the open month closes as another opens. Only
// months and days with messages (Data/daypicker). The month and the day in
// sight are the accent's, the others the platform's dark tile. A day too far
// to be read into the list (Data/daypicker pickerReach) is shown faded and
// does nothing.
//
// Motion: the months come in as a readerboard (Motion::AddBoardIn, from the
// top of what shows), a month's days unroll from under it as the call log's
// group does (Motion::Roll: the rows below move at once, the clip rolls) and
// roll up with the rows under them riding up along (RollUp: Roll's way out
// lagged and vanished here), and the picker fades out as it goes. A month's
// and a day's words stand at the same place from the tile's corner (Start's). Tiles are made in code: a month's days
// only when it opens, and a few dozen months at most stay cheap.
//
// The page shows it over everything and gives it Back. UI thread only.
//

#pragma once

#include <functional>
#include <vector>

#include "Views\DayPicker.g.h"
#include "Data\daypicker.h"

namespace Sup
{
	namespace Views
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class DayPicker sealed
		{
		public:
			DayPicker();

		internal:
			// days oldest first (readMessageDays); reach per day (pickerReach);
			// inSight: the local day the chat shows at its top.
			void Show(const std::vector<sup::data::MessageDay> &days, const std::vector<bool> &reach, int64_t inSight);
			void Hide();
			bool IsShown() const { return _shown; }

			// A day was picked: its first message's id (the picker is going).
			std::function<void(int64_t firstId)> Picked;
			// It went, picked or not.
			std::function<void()> Hidden;

		private:
			void OnShadeTapped(Platform::Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e);
			void OnRowsSized(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
			Windows::UI::Xaml::Controls::Button^ MakeMonth(size_t m);
			Windows::UI::Xaml::FrameworkElement^ MakeDays(size_t m);
			Windows::UI::Xaml::Controls::Button^ Tile(Platform::String^ text, bool on, double fontSize, double bottom);
			void Toggle(size_t m);
			void RollUp(Windows::UI::Xaml::FrameworkElement^ days);
			void BoardIn(double offset);  // offset: the scroll it opens at

			std::vector<sup::data::MessageDay> _days;
			std::vector<bool> _reach;
			std::vector<sup::data::PickerMonth> _months;
			std::vector<Windows::UI::Xaml::Controls::Button^> _monthTiles;
			int64_t _inSight;
			size_t _sightMonth;
			int _open;  // the open month, -1: none
			Windows::UI::Xaml::FrameworkElement^ _openDays;
			bool _shown;
			double _side;  // a day tile's side
		};
	}
}
