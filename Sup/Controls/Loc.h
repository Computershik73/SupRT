//
// Loc.h
// The attached property Loc.Key (spec §9): <TextBlock c:Loc.Key="SupSetupNext"/>
// sets the element's text from Localizer at once and again on every language
// switch - TextBlock.Text, TextBox.PlaceholderText, PivotItem.Header,
// AppBarButton.Label, otherwise ContentControl.Content (buttons, combo items).
//
// Why a registry and not a walk of the visual tree: a locked Pivot keeps the
// items not on screen out of the tree, and their texts must switch too. Each
// element with a key is held weakly; dead ones are dropped on the next Refresh.
//
// Registered explicitly (App::App, before any XAML loads): a DependencyProperty
// made by a static initializer runs before the XAML framework is up.
// UI thread only.
//

#pragma once

namespace Sup
{
	namespace Controls
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class Loc sealed : Windows::UI::Xaml::DependencyObject
		{
		public:
			Loc() {}  // public: the generated XAML type info may activate the owner type
			static property Windows::UI::Xaml::DependencyProperty^ KeyProperty
			{
				Windows::UI::Xaml::DependencyProperty^ get() { return s_keyProperty; }
			}
			static Platform::String^ GetKey(Windows::UI::Xaml::DependencyObject^ target);
			static void SetKey(Windows::UI::Xaml::DependencyObject^ target, Platform::String^ value);

		internal:
			static void Register();
			// Every live element with a key, in the current language.
			static void Refresh();

		private:
			static void OnKeyChanged(Windows::UI::Xaml::DependencyObject^ target,
				Windows::UI::Xaml::DependencyPropertyChangedEventArgs^ e);
			static void Apply(Windows::UI::Xaml::DependencyObject^ target, Platform::String^ key);

			static Windows::UI::Xaml::DependencyProperty^ s_keyProperty;
		};
	}
}
