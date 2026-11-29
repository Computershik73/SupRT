//
// PickerContinuation.h
// Attachments through the phone's own pickers (plan U3 task 14): WP8.1 has no
// awaitable FileOpenPicker - PickSingleFileAndContinue leaves the app, the
// picker runs on its own, and the app comes back activated with
// PickFileContinuation (App::OnActivated), possibly after the system closed
// it meanwhile. So what the pick is for travels in the picker's
// ContinuationData: the chat's JID and the kind of attachment.
//
// On the way back the file is copied into LocalFolder\sup\outbox (the picked
// file is a broker's handle: the core needs a path it can open itself, and
// the file may go from the library later) and sent with SendMedia - its type
// by the kind and the extension (a video picked from the album is a video).
// Nothing of it waits on the UI thread. A picture for our profile
// (ProfilePage) carries no JID: it goes to CropPage, which sends its square
// with UpdateProfile, not to a chat.
//
// UI thread only.
//

#pragma once

namespace Sup
{
	namespace Services
	{
		class PickerContinuation
		{
		public:
			// The attach panel's tiles that pick a file.
			enum Kind { Picture = 0, Document = 1, Audio = 2, ProfilePhoto = 3,
				Contact = 4, Location = 5,  // these two: the attach panel's, no file (Services/CardSharing)
				Sticker = 6,                // a photo to make a sticker of: to CropPage, which sends it to the chat
				GroupPhoto = 7 };           // a new group's icon: to CropPage, which hands it to NewGroupPage

			static void Pick(Platform::String^ jid, Kind kind);
			// The chat's JID the pick was for; "" when it carried none.
			static Platform::String^ JidOf(Windows::ApplicationModel::Activation::FileOpenPickerContinuationEventArgs^ args);
			// The picker came back: copies and sends the file, if one was picked.
			// AppHost is started before (App::OnActivated).
			static void Continue(Windows::ApplicationModel::Activation::FileOpenPickerContinuationEventArgs^ args);
		};
	}
}
