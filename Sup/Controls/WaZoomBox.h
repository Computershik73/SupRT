//
// WaZoomBox.h
// WhatsApp's units on any screen (spec §8.2): WhatsApp 2.18 is Silverlight,
// laid out on a 480-unit-wide screen and, on larger phones, shrunk by its
// ZoomBox (ResolutionHelper.ZoomMultiplier). WinRT 8.1 lays out in view
// pixels of its own scale, so WhatsApp's numbers (row 68, name 32, margins
// 24) taken as they are would be another size. This panel lays its one child
// out in WhatsApp's units - the box's size divided by the scale - and draws
// it scaled, so one unit is exactly as large on the screen as in WhatsApp:
// Data/wazoom says how much (the multiplier by the screen's diagonal, the
// scale by the window's width - not the box's, so a narrower box keeps the
// same units).
//
//   <c:WaZoomBox><Grid>...WhatsApp's layout, its numbers...</Grid></c:WaZoomBox>
//
// A RenderTransform, not a Viewbox: a Viewbox scales by the content's own
// size, and its content would set the scale. Text stays sharp (WinRT renders
// text through the transform).
//
// UI thread only.
//

#pragma once

namespace Sup
{
	namespace Controls
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class WaZoomBox sealed : Windows::UI::Xaml::Controls::Panel
		{
		public:
			WaZoomBox();

		protected:
			virtual Windows::Foundation::Size MeasureOverride(Windows::Foundation::Size available) override;
			virtual Windows::Foundation::Size ArrangeOverride(Windows::Foundation::Size final) override;

		private:
			// View pixels per WhatsApp unit, now.
			static double Scale();
		};
	}
}
