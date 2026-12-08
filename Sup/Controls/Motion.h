//
// Motion.h
// The storyboard pieces Sup's pages share, so the same move looks the same
// everywhere: the fly-in of the wizard's title (0.8 s, ExponentialEase 7), fades, the wizard's
// slides (ExponentialEase 6), and the phone's turnstile feather (Metro's
// launch: the frame's own turnstile does not show for the first page - it
// runs under the splash screen). The feather is the system's own, number for
// number (CommonNavigationTransitionInfo with IsStaggeringEnabled: the same
// constants in 8.1's Windows.UI.Xaml.Phone.dll and in WinUI's
// ThemeTransitions.cpp - research 2026-12-08 §13), so the launch and a Back
// from Settings are one motion; ours differed (0.35 s a row, 40 ms apart, no
// depth, the pivot turned as one slab). Each adds animations to a storyboard the
// caller begins; all on RenderTransform, Projection or Opacity, so they run
// off the UI thread. The phone's "turn off animations" (UISettings.
// AnimationsEnabled, modern Metro §5) is followed: the system's transitions
// follow it themselves, the boards made here land on their end at once
// (their key times are 0), and a board made elsewhere goes through Begin.
//
// UI thread only.
//

#pragma once

namespace Sup
{
	namespace Controls
	{
		namespace Motion
		{
			Windows::Foundation::TimeSpan Seconds(double s);

			// The phone's animations are on (Settings > ease of access).
			bool Enabled();
			// Begins a board not made by the Add* below (a XAML one, a hand-made
			// one): at once, to its end, while animations are off.
			void Begin(Windows::UI::Xaml::Media::Animation::Storyboard^ board);

			// A part of a control's template by name (the system pivot's "Header",
			// a list's "ScrollViewer": generic.xaml of SDK 8.1); null before the
			// template is applied.
			Windows::UI::Xaml::FrameworkElement^ TemplatePart(Windows::UI::Xaml::DependencyObject^ root,
				Platform::String^ name);

			// Off to the right (900, past any screen width) until delay, then 0.8 s
			// to 0, slowing down. property: e.g. "(UIElement.RenderTransform).(TranslateTransform.X)".
			void AddFlyIn(Windows::UI::Xaml::Media::Animation::Storyboard^ board,
				Windows::UI::Xaml::DependencyObject^ target, Platform::String^ property, double delay);

			// Opacity from -> to over duration after delay (from until then: no flash
			// of the element's own value).
			void AddFade(Windows::UI::Xaml::Media::Animation::Storyboard^ board,
				Windows::UI::Xaml::DependencyObject^ target, double from, double to, double delay, double duration);

			// property from fromX to toX over duration after delay, ExponentialEase 6 out.
			void AddSlide(Windows::UI::Xaml::Media::Animation::Storyboard^ board,
				Windows::UI::Xaml::DependencyObject^ target, Platform::String^ property,
				double fromX, double toX, double delay, double duration);

			// The system's feather coming in: the page shows whole at TurnstileGate
			// (what is not an element of the feather appears then, not turned), the
			// k-th element (0 the topmost on screen) begins to turn at
			// TurnstileDelay(k) - the first ones before the gate, so they show
			// already half turned, as the system's do.
			const double TurnstileGate = 0.128;
			double TurnstileDelay(unsigned k);

			// One element of the feather coming in: turned away (RotationY -80)
			// about an axis 0.1 of its own width left of its left edge and 100
			// behind the screen, hidden until delay, then 0.214 s to face the user,
			// slowing down (ExponentialEase 6). Gives target a PlaneProjection.
			void AddTurnstileIn(Windows::UI::Xaml::Media::Animation::Storyboard^ board,
				Windows::UI::Xaml::FrameworkElement^ target, double delay);

			// Begins a board of AddTurnstileIn and, once it is done, stops it and
			// takes the projections off targets: an element left with one, even
			// facing the user, is drawn through the 3D path - its text softer,
			// a list under it slower to scroll.
			void BeginTurnstile(Windows::UI::Xaml::Media::Animation::Storyboard^ board,
				const std::vector<Windows::UI::Xaml::UIElement^> &targets);

			// One tile of a readerboard opening (modern Metro §5, "board": a set of
			// tiles came): hinged at its top edge, tipped back (RotationX -60) and
			// hidden until delay, then 0.3 s to face the user, slowing down
			// (ExponentialEase 6). Gives target a PlaneProjection; BeginTurnstile
			// takes it off at the end.
			void AddBoardIn(Windows::UI::Xaml::Media::Animation::Storyboard^ board,
				Windows::UI::Xaml::FrameworkElement^ target, double delay);

			// A buzz of the phone's motor, ms: felt in silent mode too. Stopped by
			// hand as well: the first one on a chat page went on until the next
			// (Lumia 930, W10M).
			void Buzz(int ms);

			// The same, speeding up as it goes (ExponentialEase 6 in): what leaves
			// the screen, as a pivot item does on 8.1.
			void AddSlideAway(Windows::UI::Xaml::Media::Animation::Storyboard^ board,
				Windows::UI::Xaml::DependencyObject^ target, Platform::String^ property,
				double fromX, double toX, double delay, double duration);
			// A part unrolled in place from its top (modern Metro §6.2, the call
			// log's group): a clip scaled 0 -> 1 over 350 ms, ExponentialEase 6
			// out - or rolled up 1 -> 0 over 250 ms, in. Not the list's
			// AddDeleteThemeTransition: tried for the spec's "system motion" on
			// 2026-11-17, it looked far worse on the phone (the user's ruling).
			// The height is never animated (UI thread, it stutters on a 520): the
			// element is laid out at its size first. done runs at the end, before
			// the clip goes (a part rolled up is taken out there, or it shows whole
			// for a frame); the clip exists only while it moves.
			void Roll(Windows::UI::Xaml::FrameworkElement^ element, bool open, std::function<void()> done);
		}
	}
}
