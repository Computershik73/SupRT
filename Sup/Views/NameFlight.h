//
// NameFlight.h
// A chat's name on its way between its row in the chat list and the chat
// page's title (WhatsApp's ChatTitleContinuumIn, both ways): the row's name
// becomes the title when the chat opens and goes back into its row on Back.
// Not the platform's continuum, which was here first: its exit element drops
// away in one place and the entrance swoops in at another - two moves, not one.
//
// Two copies of the name fly on one path in a Popup (it outlives the
// navigation, and only transforms and opacity move them, so they fly on while
// the UI thread is busy bringing the page): one set as the place they leave,
// fading out in the first part of the way, one set as the place they go to,
// fading in under it - the two differ in size (one font: a heavier title
// showed as the name thickening on its way), and the size
// changes as it moves. What lands is the twin of the text that stands there,
// letter for letter, so the real one - hidden meanwhile - takes its place
// unseen once the page around it has faded in (App::FadeTo).
//
// To the title the name leaves at the tap: where the title stands is known
// before its page is (measured from the last chat page seen; before any,
// ChatPage.xaml's numbers from the visible bounds' top, where a page's
// content starts). Back to the row it leaves when the main page is back
// (Land, at the list's Loaded): only then can the row be measured - it may
// have moved while the chat was open (a message sent moves the chat up) -
// and until then the title's twin stands where the title stood.
//
// RestSpot is where the row's name stands at rest. At a tap its row is
// tilted under the finger (the list item's PointerDownThemeAnimation, a
// projection on the template's TiltContainer), and TransformToVisual sees the
// name through that tilt: a copy put there stood a few pixels off the name.
// So the way is measured around the tilt: the name inside TiltContainer,
// TiltContainer's layout slot in its parent, the parent in the frame.
//
// The copies are placed by the frame's coordinates, and where the Popup's own
// origin lies in them is measured each time (NameFlight.cpp, Open).
//
// The chat's picture goes with its name, one copy of it (the same picture at
// both ends, 54.4 in the row and 51.2 in the title): it stands at a fixed
// place against the name in the row and in the title alike, so its way is
// the name's, shifted. The picture's own square (its parent, with the grey
// under it) is hidden while its copy is out, as the name is.
//
// One flight at a time; UI thread only.
//

#pragma once

namespace Sup
{
	namespace Views
	{
		namespace NameFlight
		{
			// Where name (a chat row's name, in container's row) stands at rest, in
			// the frame's coordinates.
			Windows::Foundation::Point RestSpot(Windows::UI::Xaml::Controls::TextBlock^ name,
				Windows::UI::Xaml::Controls::ListViewItem^ container);

			// The tap: rowName (at spot, its RestSpot) flies to the title's place.
			// It is hidden; the caller shows it again once its page is off screen.
			// rowPicture: the row's picture, which goes along; null: the name alone.
			void Leave(Windows::UI::Xaml::Controls::TextBlock^ rowName, Windows::Foundation::Point spot,
				Platform::String^ jid, Windows::UI::Xaml::Controls::Image^ rowPicture);
			// The square a picture stands in (what is hidden while its copy flies).
			Windows::UI::Xaml::UIElement^ BoxOf(Windows::UI::Xaml::Controls::Image^ picture);
			// A name is on its way to the title: the chat page keeps its own hidden.
			bool Flying();
			// The chat page is loaded: title is shown, and the copy taken away,
			// once the copy has landed.
			void Arrive(Windows::UI::Xaml::Controls::TextBlock^ title, Windows::UI::Xaml::UIElement^ pictureBox);

			// Back from the chat jid to the main page: the title's twin stands in
			// for title (hidden) until Land. False, and nothing done, unless the
			// chat was opened by Leave - only then is there a row to go back to.
			bool Return(Windows::UI::Xaml::Controls::TextBlock^ title, Platform::String^ jid,
				Windows::UI::Xaml::Controls::Image^ picture);
			// The chat whose name waits to go back into its row; null: none.
			Platform::String^ Returning();
			// The main page is back: the waiting name flies into rowName (at spot),
			// hidden until it lands.
			void Land(Windows::UI::Xaml::Controls::TextBlock^ rowName, Windows::Foundation::Point spot,
				Windows::UI::Xaml::Controls::Image^ rowPicture);
			// Whatever flies or waits goes at once (no row, no page).
			void Cancel();
		}
	}
}
