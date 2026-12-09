//
// NewGroupPage.xaml.h
// A new group (UI spec §5.8, 2.16's GroupCreationPage and its participant
// picker; modern Metro §6.9 and the user's rulings of 2026-11-29). "Create"
// sends CreateGroup (protocol 16) and waits - the core answers once WhatsApp
// made it - then, with an icon picked, GroupAction Picture (protocol 24), and
// opens the new group's chat (App::ShowChat, the main page under it); a
// failure says 2.16's GroupCreateFail and keeps the page as it was.
//
// Built as the main page (the user: "copy the main page's logic"): the system
// pivot with "new group" over it where the connection's line stands, the
// pivot moved down by the line's height (MetroMainView's Title), the status
// bar's room the pivot's own (App's BarRoom leaves the page's top alone). One
// locked item as the setup wizard's: its header the wizard's Controls/StepStrip -
// "pick people" with "group info" greyed after it, then "group info" alone -
// its content the step; the steps change as the wizard's do (SetupPage::Leave /
// Enter): the old step slides 40 away / fades in 0.12 s, then the new one comes
// 60 in from its side and fades in over 0.35 s, while the strip slides as a
// pivot's headers over the whole of it, apart from the content.
//  Step 1: the people in letter groups as the main page's people tab, with the
//    phone's check boxes (centred on the row's picture: the theme's checkbox
//    margin is overridden for this list) - never ourselves. Once one is ticked,
//    on top "selected" over those picked as the main page's pinned tiles (no
//    "+"; they come and go as items with the theme's add/delete motion; a tap
//    takes one off) and "people" over the list - not before. That part is
//    pinned over the list, not its header (the author's word, 2026-12-09: it
//    stays while the list is flicked); as its height changes the list slides
//    from where it stood (OnPickedSized), and the last one unticked, it fades
//    as the list slides up. "Next" once there is one.
//  Step 2: the icon (a tap picks a picture: PickerContinuation GroupPhoto ->
//    CropPage, which hands the square back through SetPicture) beside the
//    subject's box, and "participants" over them as the group info page lists
//    its own. "Previous" (or Back) returns to step 1 with the ticks kept;
//    "create" once there is a subject.
//
// Cached (NavigationCacheMode Required): the picker leaves the app and CropPage
// comes in between, and the page must be there as it was when they go back.
// A new navigation to it starts it over (Reset). UI thread only.
//

#pragma once

#include <string>

#include "Pages\NewGroupPage.g.h"
#include "Controls\StepStrip.h"

namespace Sup
{
	namespace Pages
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class NewGroupPage sealed
		{
		public:
			NewGroupPage();

		internal:
			// CropPage's square for the icon (a JPEG's path).
			static void SetPicture(const std::string &path);

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;
			virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

		private:
			void Reset();
			void ShowTexts();
			void ShowHeader();
			void ShowPicture();
			void OnChanged(Platform::Object^ sender, Windows::UI::Xaml::Controls::TextChangedEventArgs^ e);
			void OnSelectionChanged(Platform::Object^ sender, Windows::UI::Xaml::Controls::SelectionChangedEventArgs^ e);
			void OnCreateClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnNextClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnPreviousClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnPictureClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnTileClick(Platform::Object^ sender, Windows::UI::Xaml::Controls::ItemClickEventArgs^ e);
			void OnTilesPanelLoaded(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnSized(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
			void OnTitleSized(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
			void OnPickedSized(Platform::Object^ sender, Windows::UI::Xaml::SizeChangedEventArgs^ e);
			void UpdateCreate();
			void ShowPicked();
			void FitTiles();
			void Step(bool naming);
			void Leave(Windows::UI::Xaml::FrameworkElement^ from, Windows::UI::Xaml::FrameworkElement^ to, int direction);

			bool _busy;
			bool _naming;  // step 2
			bool _moving;  // a step change under way: taps wait it out
			double _tileSide;
			Platform::Collections::Vector<Platform::Object^>^ _picked;  // the tiles' and the participants' (kept: tiles animate)
			Windows::UI::Xaml::Controls::ItemsWrapGrid^ _tilesPanel;
			Sup::Controls::StepStrip^ _strip;  // the step names, the one item's Header
			Windows::UI::Xaml::Media::Animation::Storyboard^ _pickedBoard;  // the pinned part going away, or null
			Windows::Foundation::EventRegistrationToken _backToken;
		};
	}
}
