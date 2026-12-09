//
// MediaCell.h
// One cell of a chat's media grid (design U4 §4.4) - WhatsApp 2.16's
// MediaMultiSelector ItemTemplate x 0.8: 98 -> 78.4 square, the preview
// UniformToFill; with no preview yet the tile on the accent with the kind's
// picture (2.16's AccentBackground*Icon); a video under a 0.1 black veil
// with the play button 42 -> 33.6; audio and voice notes the accent tile with
// WhatsApp's audio picture (2.16 had no audio preview either).
//
//   <c:MediaCell Item="{Binding}"/>   (Item: ViewModels::MediaItem)
//
// The cell hears its item (PropertyChanged: the preview came, a download
// finished) and decodes the preview at its own size (DecodePixelWidth in
// raw pixels) from the item's JPEG bytes, asking the core for it once when
// missing (ThumbWanted: its own, the item's model hears the answer - the
// info page's strip has cells before any grid set it); while the core is not
// there to be asked (the app just came back from the background) the cell
// asks again every second - asked once only, it stayed a blank tile. A newer
// item drops the older's decode. Its size is the user's (the grid's 78.4, the strip's quarter
// of the page). The template is implicit, in Themes/WhatsApp.xaml; Register
// before any XAML.
// UI thread only.
//

#pragma once

#include <functional>

#include "ViewModels\MediaItem.h"

namespace Sup
{
	namespace Controls
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class MediaCell sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			MediaCell();

			property Platform::Object^ Item
			{
				Platform::Object^ get();
				void set(Platform::Object^ value);
			}
			static property Windows::UI::Xaml::DependencyProperty^ ItemProperty
			{
				Windows::UI::Xaml::DependencyProperty^ get() { return s_itemProperty; }
			}

		internal:
			static void Register();
			// Set by the page showing the grid: ask its model for the preview.
			static std::function<void(ViewModels::MediaItem^)> ThumbWanted;

		protected:
			virtual void OnApplyTemplate() override;

		private:
			static void OnItemChanged(Windows::UI::Xaml::DependencyObject^ target,
				Windows::UI::Xaml::DependencyPropertyChangedEventArgs^ e);
			void Listen(ViewModels::MediaItem^ item);
			void Show();
			void AskLater();  // the preview again in a second, until the core takes the request

			Windows::UI::Xaml::DispatcherTimer^ _retry;
			Windows::UI::Xaml::Controls::Image^ _picture;
			Windows::UI::Xaml::UIElement^ _video;
			Windows::UI::Xaml::UIElement^ _audio;
			Windows::UI::Xaml::UIElement^ _photo;
			ViewModels::MediaItem^ _listened;
			Windows::Foundation::EventRegistrationToken _token;
			int64_t _shownId;
			bool _shownThumb;
			int _generation;

			static Windows::UI::Xaml::DependencyProperty^ s_itemProperty;
		};
	}
}
