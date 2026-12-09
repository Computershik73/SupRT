//
// JumpGrid.h
// The letters of a SemanticZoom's zoomed-out view (favorites, all) as the
// phone's own jump list draws them - the Start screen's app list, People:
// four tiles a row across the whole width, 19.2 from the sides, 9.6 apart,
// the letter at the bottom left, the empty ones on #1F1F1F (the system's
// JumpListItem*Converter brushes). The look is a style (WaJumpGridStyle,
// Themes/WhatsApp.xaml); the tiles' size is not: it follows the screen's
// width (384..~600 DIP), which XAML cannot divide by four - an ItemsWrapGrid
// takes a fixed ItemWidth, so Fit sets it from the grid's width after each
// layout of the grid. Before, the tiles were WhatsApp's 54.4 squares at the
// left edge: Silverlight's LongListSelector sized its jump list itself.
//
// UI thread only.
//

#pragma once

namespace Sup
{
	namespace Views
	{
		namespace JumpGrid
		{
			// Keeps grid's tiles four to a row across its width, and takes the
			// per-tile container transitions off it. grid has WaJumpGridStyle.
			void Fit(Windows::UI::Xaml::Controls::GridView^ grid);
		}
	}
}
