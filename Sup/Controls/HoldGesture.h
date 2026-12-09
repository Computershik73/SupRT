//
// HoldGesture.h
// A press held still for 0.8 s on an element - the "hold" of the phone's
// own gesture, recognized by hand. The probe S1 saw neither Holding nor
// RightTapped reach the items of WhatsApp's inverted message list (a ListView
// flipped with ScaleY -1, spec UI §6.1), though PointerPressed did (spec UI
// §12.1); the emulator it ran on turned out to pass a press on only with its
// release, so MessageListView listens to both this and Holding.
//
// The rule is the platform's: 0.8 s still, cancelled by a move of more than
// 9.6 DIP (the phone's 12 px tap slop x 0.8), a release, a lost capture or a
// cancel - the ScrollViewer takes the pointer over the moment a pan starts,
// so a scroll never ends in a menu. Handlers are added with handledEventsToo:
// the list's ScrollViewer marks the presses handled.
//
// held gets the element the press began on (the deepest, for the caller to
// walk up to its container) and the point in the target's coordinates. One
// press at a time; a second finger cancels. UI thread only; the target holds
// the gesture alive through its handlers, the owner keeps the handle to
// Detach.
//

#pragma once

#include <functional>

namespace Sup
{
	namespace Controls
	{
		ref class HoldGesture sealed
		{
		internal:
			HoldGesture(Windows::UI::Xaml::UIElement^ target,
				std::function<void(Windows::UI::Xaml::UIElement^ source, Windows::Foundation::Point at)> held);
			void Detach();
			// A hold fired since this press began: the release is not a tap.
			bool Fired() const { return _fired; }

		private:
			void OnPressed(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void OnMoved(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void OnEnded(Platform::Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e);
			void OnTick(Platform::Object^ sender, Platform::Object^ e);
			void Cancel();

			Platform::WeakReference _target;
			std::function<void(Windows::UI::Xaml::UIElement^, Windows::Foundation::Point)> _held;
			Windows::UI::Xaml::DispatcherTimer^ _timer;
			Windows::UI::Xaml::UIElement^ _source;   // where the press began; nullptr: none
			Windows::Foundation::Point _start;
			unsigned _pointer;
			bool _fired;
			Windows::UI::Xaml::Input::PointerEventHandler^ _pressed;
			Windows::UI::Xaml::Input::PointerEventHandler^ _moved;
			Windows::UI::Xaml::Input::PointerEventHandler^ _ended;
		};
	}
}
