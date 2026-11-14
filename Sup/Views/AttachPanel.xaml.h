//
// AttachPanel.xaml.h
// The tiles in the keyboard's place (ChatPage's attach mode) - WhatsApp
// 2.16's AttachPanel as modern Metro's (spec M §6.3): three across, each
// square (MeasureOverride; AttachPanel.xaml says why),
// opening as a readerboard (Open) and pressed as the phone's buttons are. A tile reports its kind (PickerContinuation::Kind, its Tag in
// XAML - on the phone every tile opened the photo picker while the kind came
// from comparing the click's sender with the named buttons); the page closes the
// panel and opens what the kind needs. Its words follow the language (Refresh).
//
// UI thread only.
//

#pragma once

#include <functional>

#include "Views\AttachPanel.g.h"

namespace Sup
{
	namespace Views
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class AttachPanel sealed
		{
		public:
			AttachPanel();

		internal:
			// Its height on a page this wide: two rows of tiles and their margins.
			// The emoji keyboard takes the same, so the input line stays put
			// between the two.
			static double HeightFor(double width);
			std::function<void(int kind)> Chosen;  // PickerContinuation::Kind
			void Refresh();
			// Shown: its tiles come as a readerboard (modern Metro §5).
			void Open();

		protected:
			virtual Windows::Foundation::Size MeasureOverride(Windows::Foundation::Size available) override;

		private:
			void OnTile(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
		};
	}
}
