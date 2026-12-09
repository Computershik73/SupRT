//
// FlowButton.h
// The setup wizard's buttons (spec §8.5): a full-width row, the text at one
// edge in lower case, a round icon at the other. The circle - its size, its
// stroke, how it greys when disabled - is AppBarButton's of SDK 8.1 part for
// part (Themes/Generic.xaml), and the icon is an IconElement as there, so the
// wizard's icons look exactly like the app bar's. A press tilts the row as a
// plain Button's of 8.1 without the plate, and fills the circle as the app
// bar's, the icon in its pressed colour: once the fill was left out (it read as
// a toggled state), but a tilt alone did not show a tap was taken (the author's
// word, 2026-12-09). Released, the circle is empty again.
//
//   <c:FlowButton c:Loc.Key="SupSetupNext"><c:FlowButton.Icon><SymbolIcon Symbol="Forward"/></c:FlowButton.Icon></c:FlowButton>
//
// A Button subclass, not a Button style with attached properties: a
// TemplateBinding in WinRT cannot read an attached property. IconSide moves
// the parts from code (no visual state for it): the text at one edge and the
// icon at the other, or - LeftWithText, a row of a list ("add participant") -
// the ring in the middle of where the rows' pictures stand (54.4 wide) and
// the text where their names start, 14.4 after it.
//
// Registered explicitly (App::App) before any XAML loads.
//

#pragma once

namespace Sup
{
	namespace Controls
	{
		public enum class FlowIconSide
		{
			Left,
			Right,
			LeftWithText,
		};

		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class FlowButton sealed : Windows::UI::Xaml::Controls::Button
		{
		public:
			FlowButton();

			property Windows::UI::Xaml::Controls::IconElement^ Icon
			{
				Windows::UI::Xaml::Controls::IconElement^ get();
				void set(Windows::UI::Xaml::Controls::IconElement^ value);
			}
			property FlowIconSide IconSide
			{
				FlowIconSide get();
				void set(FlowIconSide value);
			}
			static property Windows::UI::Xaml::DependencyProperty^ IconProperty
			{
				Windows::UI::Xaml::DependencyProperty^ get() { return s_iconProperty; }
			}
			static property Windows::UI::Xaml::DependencyProperty^ IconSideProperty
			{
				Windows::UI::Xaml::DependencyProperty^ get() { return s_iconSideProperty; }
			}

		internal:
			static void Register();

		protected:
			virtual void OnApplyTemplate() override;

		private:
			static void OnIconSideChanged(Windows::UI::Xaml::DependencyObject^ target,
				Windows::UI::Xaml::DependencyPropertyChangedEventArgs^ e);
			void ApplySide();

			Windows::UI::Xaml::FrameworkElement^ _text;
			Windows::UI::Xaml::FrameworkElement^ _icon;

			static Windows::UI::Xaml::DependencyProperty^ s_iconProperty;
			static Windows::UI::Xaml::DependencyProperty^ s_iconSideProperty;
		};
	}
}
