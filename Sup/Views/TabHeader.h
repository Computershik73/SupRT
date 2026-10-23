//
// TabHeader.h
// The Metro main page's row of tabs over its pivot (spec §8.4): WhatsApp
// 2.18's TabHeaderControl + ContactsPagePivotHeader, its numbers as they were
// in its units (no zoom now: the whole row goes with the 2.16 page): one label per pivot item in equal
// columns 8 apart, Light 32 with 8 above and below; a bar of 3 under the
// selected one; after a label a badge - a circle of 24 with the count in 16
// white, the accent on the selected tab and PhoneInactiveBrush on the
// others. While a badge shows, a label longer than 7 characters is cut to 5
// and "…" (BadgeIndicator.MaxLength). A tap on a label selects that item.
//
// Built in code, as WhatsApp's. The labels are set here, not by Loc.Key -
// the cut needs the text - and again after a language switch. The pivot is
// held weakly: it holds this row's handler.
//
// UI thread only.
//

#pragma once

#include <vector>

namespace Sup
{
	namespace Views
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class TabHeader sealed : Windows::UI::Xaml::Controls::UserControl
		{
		public:
			TabHeader();
			virtual ~TabHeader();  // the language subscription goes with the row

		internal:
			// One label per item of pivot, by string key; follows its selection.
			void Attach(Windows::UI::Xaml::Controls::Pivot^ pivot, const std::vector<Platform::String^> &keys);
			// The badge of item index: hidden at 0.
			void SetCount(int index, int count);

		private:
			void Select(int index);
			void ShowLabel(size_t index);

			struct Badge
			{
				Platform::String^ key;
				Windows::UI::Xaml::Controls::TextBlock^ label;
				Windows::UI::Xaml::Controls::Grid^ grid;
				Windows::UI::Xaml::Shapes::Ellipse^ circle;
				Windows::UI::Xaml::Controls::TextBlock^ count;
			};

			Windows::UI::Xaml::Controls::Grid^ _root;
			Windows::UI::Xaml::Shapes::Rectangle^ _bar;
			std::vector<Badge> _badges;
			Platform::WeakReference _pivot;
			Windows::Foundation::EventRegistrationToken _selectionToken;
			int _languageSubscription;  // Localizer's, for the life of the row
		};
	}
}
