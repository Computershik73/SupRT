//
// SupTitle.h
// The big "Sup" over a pivot (spec §8.4): the setup wizard and the Zune main
// page place it with this same code, so it stands to the pixel in the same
// spot on both and the step from one to the other shows no jump.
//
//   <Pivot.Title><c:SupTitle x:Name="Title"/></Pivot.Title>   + Title->Fit(pivot)
//
// The size makes the letters, by their outlines (TextLineBounds="Tight"),
// span the pivot's width; below the baseline only the "p"'s tail is kept
// (Data/titlefit kTitleTail), the rest is clipped; the pivot title's own
// margins (the template part TitleContentControl) are taken away and "Sup"
// rises past the top of the screen, leaving kTitleVisible over the pivot.
// RenderTransform is a TranslateTransform of its own: the fly-in moves it
// (Motion::AddFlyIn, "(UIElement.RenderTransform).(TranslateTransform.X)").
//
// SetSmall turns it into the Metro style's small "SUP" (a system pivot
// title: its margins, Segoe WP SemiBold at TextStyleLargeFontSize) and back.
// Both texts are in the template; the one not shown takes no room (a
// negative bottom margin of its height) so it can still be drawn during the
// morph, which moves only RenderTransforms and opacity (FLIP, see Morph):
// a font size animated frame by frame would lay out the page each frame.
// Only the room under it follows by layout: a spacer margin eased to 0.
//
// UI thread only.
//

#pragma once

namespace Sup
{
	namespace Controls
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class SupTitle sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			SupTitle();

		internal:
			// Again whenever the pivot's size changes; the title refits by itself
			// when its own text resizes.
			void Fit(Windows::UI::Xaml::Controls::Pivot^ pivot);
			// The Metro style's small title (true) or the big "Sup"; animate: the
			// texts morph into each other and the pivot's content follows.
			void SetSmall(bool compact, bool animate);
			// A part of the system pivot's template by name (generic.xaml of SDK
			// 8.1); null before the template is applied.
			static Windows::UI::Xaml::FrameworkElement^ TemplatePart(Windows::UI::Xaml::DependencyObject^ root,
				Platform::String^ name);

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void Layout();
			void Morph(Windows::UI::Xaml::Controls::Pivot^ pivot, bool compact);
			void OnRendering(Windows::Foundation::TimeSpan time);
			void ApplySpacer();

			Windows::UI::Xaml::Controls::TextBlock^ _text;   // "Sup"
			Windows::UI::Xaml::Controls::TextBlock^ _small;  // "SUP"
			Platform::WeakReference _pivot;
			Windows::UI::Xaml::Media::Animation::Storyboard^ _morph;
			double _fittedWidth;
			bool _isSmall;
			double _smallTop;     // the line's room above the capitals; < 0 not measured yet
			double _smallBottom;  // and below the baseline
			double _spacer;       // extra room under the title while the morph runs
			double _spacerFrom;
			double _morphStart;   // seconds of RenderingTime; < 0 not started
			bool _rendering;
			Windows::Foundation::EventRegistrationToken _renderToken;
		};
	}
}
