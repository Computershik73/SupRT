//
// ProbePage.xaml.h
// The probes S1-S4 of the 2.16 UI spec (§12), run by hand on the emulators
// and the phone before the chat is built on what they show:
//   S1 - an inverted ListView (ScaleY -1 on the list and on each container,
//        newest first) switching ItemsUpdatingScrollMode as WhatsApp's
//        inverted LongListSelector needed: KeepScrollOffset at the bottom,
//        KeepItemsInView away from it (8.1 has no KeepLastItemInView);
//   S2 - emoji through the packaged COLR font, in TextBlock, RichTextBlock
//        and TextBox, in a RichTextBlock whose emoji are runs of that font
//        alone (as the bubbles will have them), and 500 rows of them;
//   S3 - the device's scale of resources (which of scale-100/140/240 MRT
//        picks) and WhatsApp's app bar PNG beside a system glyph;
//   S4 - the room for a bubble's time: an InlineUIContainer of its width or
//        WhatsApp's trailing spaces, scrolled over 500 rows.
// S1 writes over its list which of PointerPressed, Holding and RightTapped
// reach a bubble (on the emulators only the first did: spec UI §12.1); S2's
// large line hides on a tap, so its 500 rows get room to scroll on WVGA.
// The containers of S1 get their own ScaleTransform in ContainerContentChanging:
// one Transform object in a style setter would be shared by every container.
// Frames per second are counted from CompositionTarget::Rendering.
//
// Debug only (Settings shows its button without NDEBUG). Removed once the
// phone has run it too (spec UI §12.1: kept until then). UI thread only.
//

#pragma once

#include "Pages\ProbePage.g.h"

namespace Sup
{
	namespace Pages
	{
		public ref class ProbePage sealed
		{
		public:
			ProbePage();

		private:
			void Attach();
			void Detach();
			void ShowAppBar();
			void FillS1();
			void OnS1Changing(Windows::UI::Xaml::Controls::ListViewBase^ sender,
				Windows::UI::Xaml::Controls::ContainerContentChangingEventArgs^ args);
			void OnS1Holding(Platform::Object^ sender, Windows::UI::Xaml::Input::HoldingRoutedEventArgs^ e);
			void OnS1RightTapped(Platform::Object^ sender, Windows::UI::Xaml::Input::RightTappedRoutedEventArgs^ e);
			void OnS1Pressed(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void OnS1ViewChanged();
			void ShowS1Info();
			void FillS2();
			void OnS2LargeTapped(Platform::Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e);
			void ShowS3();
			void OnS4Changing(Windows::UI::Xaml::Controls::ListViewBase^ sender,
				Windows::UI::Xaml::Controls::ContainerContentChangingEventArgs^ args);
			void FillS4();

			Platform::Collections::Vector<Platform::String^>^ _s1Items;
			int _s1Newest;   // the number of the next "new" message
			int _s1Oldest;   // the number of the next "older" one
			Windows::UI::Xaml::Controls::ScrollViewer^ _s1Scroller;
			Windows::Foundation::EventRegistrationToken _s1ViewToken;
			bool _s4Inline;  // S4: InlineUIContainer (true) or trailing spaces

			Windows::Foundation::EventRegistrationToken _backToken;
			Windows::Foundation::EventRegistrationToken _renderToken;
			Windows::UI::Xaml::DispatcherTimer^ _fpsTimer;
			int _frames;
			bool _attached;
		};
	}
}
