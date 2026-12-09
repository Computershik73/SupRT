//
// JumpGrid.cpp
//

#include "pch.h"
#include "Views\JumpGrid.h"

#include <cmath>

using namespace Sup::Views;

using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

namespace
{
	const int kColumns = 4;
	// WaJumpGridStyle: the grid's Padding 19.2 left and 19.2 - 9.6 right, a
	// tile's Margin 9.6 right and bottom - so the last tile's gap fills the
	// right padding up to 19.2 and four cells are the panel's whole width.
	const double kSide = 19.2;
	const double kGap = 9.6;

	void Size(GridView^ grid)
	{
		auto panel = dynamic_cast<ItemsWrapGrid^>(grid->ItemsPanelRoot);
		const double width = grid->ActualWidth;
		if (panel == nullptr || width <= 0)
		{
			return;  // not laid out yet
		}
		// A cell is a tile and the gap after it. Down to 1/100 DIP: a hair too
		// wide and the panel wraps at three.
		const double cell = std::floor((width - 2 * kSide + kGap) / kColumns * 100) / 100;
		if (cell <= kGap || panel->ItemWidth == cell)
		{
			return;
		}
		panel->ItemWidth = cell;
		panel->ItemHeight = cell;
	}
}

void JumpGrid::Fit(GridView^ grid)
{
	// No entrance, add or reorder animation per tile (WaJumpGridStyle says
	// why). Here, not in the style: a setter's collection would be one object
	// shared by every grid of the style.
	grid->ItemContainerTransitions = ref new Windows::UI::Xaml::Media::Animation::TransitionCollection();
	// LayoutUpdated, not Loaded or SizeChanged: the panel is made only once the
	// grid has items, which may come with no change of size. Size returns at
	// once when the cell already fits.
	WeakReference weak(grid);
	grid->LayoutUpdated += ref new Windows::Foundation::EventHandler<Object^>([weak](Object^, Object^)
	{
		if (GridView^ g = weak.Resolve<GridView>())
		{
			Size(g);
		}
	});
}
