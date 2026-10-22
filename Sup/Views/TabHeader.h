//
// TabHeader.h
// The Metro main page's row of tabs over its pivot (spec §8.4): WhatsApp
// 2.18's TabHeaderControl + ContactsPagePivotHeader. One label per pivot item
// in equal columns (8 apart), Light 32; a bar of 3 under the selected one; a
// badge after a label - an accent circle of 24 with the count in 16 white,
// grey when its tab is not selected. A tap on a label selects that item.
// Silverlight's sizes times 0.8, as ChatItemControl's.
//
// Built in code, as WhatsApp's (no XAML of its own). The labels are Loc.Key's:
// they switch with the language. The pivot is held weakly - it holds this
// row's handler - so neither keeps the other alive.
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

		internal:
			// One label per item of pivot, by string key; follows its selection.
			void Attach(Windows::UI::Xaml::Controls::Pivot^ pivot, const std::vector<Platform::String^> &keys);
			// The badge of item index: hidden at 0.
			void SetCount(int index, int count);

		private:
			void Select(int index);

			struct Badge
			{
				Windows::UI::Xaml::Controls::Grid^ grid;
				Windows::UI::Xaml::Shapes::Ellipse^ circle;
				Windows::UI::Xaml::Controls::TextBlock^ count;
			};

			Windows::UI::Xaml::Controls::Grid^ _root;
			Windows::UI::Xaml::Shapes::Rectangle^ _bar;
			std::vector<Badge> _badges;
			Platform::WeakReference _pivot;
			Windows::Foundation::EventRegistrationToken _selectionToken;
		};
	}
}
