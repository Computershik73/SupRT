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
			// A part of the system pivot's template by name (generic.xaml of SDK
			// 8.1); null before the template is applied.
			static Windows::UI::Xaml::FrameworkElement^ TemplatePart(Windows::UI::Xaml::DependencyObject^ root,
				Platform::String^ name);

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void Layout();

			Windows::UI::Xaml::Controls::TextBlock^ _text;
			Platform::WeakReference _pivot;
			double _fittedWidth;
		};
	}
}
