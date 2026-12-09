//
// StepStrip.h
// A locked pivot's steps as its headers (the setup wizard, a new group): the
// step's name and, greyed, the steps still ahead, sliding as a pivot slides
// its headers on a step change - apart from the content, which leaves and
// enters by itself (the author's word, 2026-12-09). A strip of our own because
// a locked pivot of 8.1 hides every header but the selected one (their
// UnselectedLocked state: opacity 0), and the one item's header faded with the
// content. Panel is the item's Header, so the strip stands where the pivot puts
// a header and takes its face and its foreground (CharacterSpacing -25, the
// selected header's brush) by inheritance.
//
// Forward, the step done slides out to the left fading - done steps never come
// back, no cycle - and the next whitens into its place; back, the earlier one
// comes in from the left. Grey is the pivot's unselected 0.4 as opacity: a
// colour animation would be dependent. The end values are set before Begin and
// the board only stopped at its end (probes D3, D4); a move before the last
// one ended stops it and starts from scratch.
//
// UI thread only.
//

#pragma once

#include <vector>

namespace Sup
{
	namespace Controls
	{
		ref class StepStrip sealed
		{
		internal:
			StepStrip();

			// For PivotItem::Header.
			Windows::UI::Xaml::Controls::StackPanel^ Panel() const { return _panel; }
			// At rest: names[0] the step's, the rest the steps ahead, greyed.
			void Show(const std::vector<Platform::String^> &names);
			// A step change. names during the slide: forward [from, to, ahead...],
			// back [to, from, ahead...]; fromStays: going back, from is still ahead
			// of to (greys, else fades out). rest: the strip at rest after it.
			void Move(const std::vector<Platform::String^> &names, int direction, bool fromStays,
				const std::vector<Platform::String^> &rest, double seconds);

		private:
			void Build(const std::vector<Platform::String^> &names);

			Windows::UI::Xaml::Controls::StackPanel^ _panel;
			Windows::UI::Xaml::Media::TranslateTransform^ _shift;
			Windows::UI::Xaml::Media::Animation::Storyboard^ _board;  // the slide under way, or null
		};
	}
}
