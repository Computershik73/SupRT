//
// Motion.h
// The storyboard pieces Sup's pages share (setup wizard now, the Zune main
// page in phase 3), so the same move looks the same everywhere: the WP7
// panorama fly-in of "Sup" (0.8 s, ExponentialEase 7), fades, and the
// wizard's slides (ExponentialEase 6). Each adds one animation to a
// storyboard the caller begins.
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

			// The same, speeding up as it goes (ExponentialEase 6 in): what leaves
			// the screen, as a pivot item does on 8.1.
			void AddSlideAway(Windows::UI::Xaml::Media::Animation::Storyboard^ board,
				Windows::UI::Xaml::DependencyObject^ target, Platform::String^ property,
				double fromX, double toX, double delay, double duration);
		}
	}
}
