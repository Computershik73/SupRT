//
// QuietTransitionInfo.h
// A navigation with no transition at all, both ways: Frame.Navigate(type,
// parameter, ref new QuietTransitionInfo()). The frame asks the info for its
// storyboards, and NavigationTransitionInfo's own CreateStoryboards makes none
// (8.1's Windows.UI.Xaml.dll in IDA, and WinUI's source - research 2026-12-08
// §5); the stack entry keeps the info, so Back from that page is quiet too.
// For the main page after the wizard (whose title stays where the wizard left
// it); the first page takes the frame's own transition, as the system plays it.
//
// It replaces App::Quietly, which took the frame's transitions off and put
// them back half a second after the new page's Loaded: 8.1 reads them at the
// new page's first layout, later than Loaded at times, so the turnstile still
// played now and then; W10M's core gives a page without transitions one of
// its own, so taking them off did nothing there. An info of the navigation's
// own is the frame's first choice on both.
//
// Only Get/SetNavigationStateCore can be overridden on 8.1; the state is
// empty. The type is in App.xaml's resources so XAML knows it: the frame
// makes it again by name when SuspensionManager restores the stack.
//

#pragma once

namespace Sup
{
	namespace Controls
	{
		public ref class QuietTransitionInfo sealed : Windows::UI::Xaml::Media::Animation::NavigationTransitionInfo
		{
		public:
			QuietTransitionInfo() {}

		protected:
			virtual Platform::String^ GetNavigationStateCore() override
			{
				return L"";
			}

			virtual void SetNavigationStateCore(Platform::String^ navigationState) override
			{
				(void) navigationState;
			}
		};
	}
}
