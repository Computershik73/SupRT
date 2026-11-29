//
// Dialogs.h
// Every pop-up of the app is a ContentDialog whose title looks as the main
// page's tabs do - Segoe WP Light 32, in lower case (the user's ask,
// 2026-11-29; the look is Themes/WhatsApp.xaml's implicit ContentDialog
// style, the lower case is the caller's: TextBlock has no text transform on
// 8.1). The system's MessageDialog draws its own title and takes no style, so
// the app has none. ContentDialog::ShowAsync throws while another dialog is
// up: then nothing is shown and done is not called.
//
// UI thread only.
//

#pragma once

#include <functional>

namespace Sup
{
	namespace Services
	{
		class Dialogs
		{
		public:
			// A note and "ok"; title nullptr: none.
			static void Tell(Platform::String^ text, Platform::String^ title = nullptr);
			// A question: done(true) after yes; no and Back are false.
			static void Ask(Platform::String^ title, Platform::String^ text, Platform::String^ yes, Platform::String^ no,
				std::function<void(bool)> done);
			// A dialog made by the caller (its own content), shown; done with the answer.
			static void Show(Windows::UI::Xaml::Controls::ContentDialog^ dialog,
				std::function<void(Windows::UI::Xaml::Controls::ContentDialogResult)> done);
			// The text as a dialog's content: wrapped (a string Content is drawn on one line, cut at the edge).
			static Windows::UI::Xaml::Controls::TextBlock^ Body(Platform::String^ text);
		};
	}
}
