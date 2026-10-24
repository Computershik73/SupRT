//
// ProfilePhoto.xaml.h
// The picture of a contact's or a group's info page and its zoom (design U4
// §4.2): first the 64x64 avatar the chat list has, then the full picture of
// the core's Profile. A tap - when there is a full picture - zooms it over
// the whole page as 2.16's EnterProfileImage did: from the picture's place
// and size (0.41666 of the page's width - 200 of 480) to the page's width in
// its middle, 0.3 s, ExponentialEase 6 out, the page fading out in 0.1 s;
// back (Unzoom, Back) in 0.2 s with the picture fading. The page lends a panel
// over everything for it (SetZoomHost) - a picture inside a scrolling list
// cannot cover the page - and swaps its app bar for "save" while zoomed
// (ZoomChanged); Save copies the full picture into the phone's Saved Pictures.
//
// Pictures are read into memory and decoded at the size shown (DecodePixelWidth
// in raw pixels): a BitmapImage on the file's URI keeps the core's file open
// (U3), and a full photo decoded whole costs megabytes. A newer SetPhoto
// drops the answers of an older one. UI thread only.
//

#pragma once

#include <functional>

#include "Views\ProfilePhoto.g.h"

namespace Sup
{
	namespace Views
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class ProfilePhoto sealed
		{
		public:
			ProfilePhoto();

		internal:
			// Paths as the core wrote them ("" none); group: the default picture's kind.
			void SetPhoto(Platform::String^ avatarPath, Platform::String^ photoPath, bool group);
			// host: a panel over the whole page; content: what fades while zoomed.
			void SetZoomHost(Windows::UI::Xaml::Controls::Panel^ host, Windows::UI::Xaml::UIElement^ content);
			std::function<void(bool zoomed)> ZoomChanged;
			// false: it was not zoomed (Back goes on).
			bool Unzoom();
			// The full picture into Saved Pictures; done(true) when saved.
			void Save(std::function<void(bool saved)> done);

		private:
			void OnTap(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void Load(Platform::String^ path, int pixelWidth, std::function<void(Windows::UI::Xaml::Media::ImageSource^)> done);
			void Zoom();

			Platform::String^ _avatarPath;
			Platform::String^ _photoPath;
			int _generation;
			bool _zoomed;
			Windows::UI::Xaml::Controls::Panel^ _host;
			Windows::UI::Xaml::UIElement^ _content;
			Windows::UI::Xaml::Controls::Image^ _large;
			Windows::UI::Xaml::Media::Animation::Storyboard^ _running;
		};
	}
}
