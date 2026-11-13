//
// ChatMediaPage.xaml.h
// A chat's photos and videos one by one, full screen (plan U4 task 10, design
// §4.5) - WhatsApp 2.16's ChatMediaPage: a FlipView from older to newer over
// MediaModel's viewer list, opened at "<jid>|<msgId>"; each page zooms (a
// ScrollViewer, up to 4x); over it, hidden and shown by a tap, "N OF M", a
// group's name, the caption, who and when, and the menu (save, forward,
// share, delete - Services/MediaActions). A video is its preview and a play
// button: the phone's app plays it, Sup has no player. What is not on the
// phone yet gets a download button and its progress.
//
// The pages are FlipViewItems made here, not a template over the model's
// list: a FlipView has no ContainerContentChanging to load and drop pictures
// by, and an item that is its own container is never recycled under a load in
// flight. Only the page shown is decoded from its file (at twice the
// screen's width, enough for the zoom); its two neighbours show previews, the
// rest nothing - full pictures of a whole chat would not fit a 512 MB phone.
// When the model's list changes (a photo came or was deleted) the pages are
// made again and the one shown stays by its id.
//
// Not cached; the status bar is hidden while it shows. UI thread only.
//

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Pages\ChatMediaPage.g.h"
#include "ViewModels\MediaModel.h"

namespace Sup
{
	namespace Pages
	{
		// One page of the FlipView.
		struct MediaSlot
		{
			Windows::UI::Xaml::Controls::ScrollViewer^ scroll;
			Windows::UI::Xaml::Controls::Image^ image;
			int64_t id;
			int asked;  // 0 nothing, 1 the preview, 2 the file
			int shown;
		};

		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class ChatMediaPage sealed
		{
		public:
			ChatMediaPage();

		internal:
			static void Show(Platform::String^ jid, int64_t msgId);

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;
			virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			void Sync();
			void Select();
			void Load(size_t at, int level);
			std::function<void(Windows::UI::Xaml::Media::ImageSource^)> Shower(int64_t id, int level);
			void Listen(ViewModels::MediaItem^ item);
			void ShowChrome();
			ViewModels::MediaItem^ Current();
			void OnSelectionChanged(Platform::Object^ sender, Windows::UI::Xaml::Controls::SelectionChangedEventArgs^ e);
			void OnTapped(Platform::Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e);
			void OnFlipSizeChanged(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
			void OnActionClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnMenuClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);

			std::string _jid;
			int64_t _currentId;
			bool _building;
			std::unique_ptr<ViewModels::MediaModel> _model;
			std::vector<MediaSlot> _slots;
			ViewModels::MediaItem^ _listened;
			Windows::Foundation::EventRegistrationToken _listenToken;
			int _modelSubscription;
			int _thumbSubscription;
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
