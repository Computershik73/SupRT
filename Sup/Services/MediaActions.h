//
// MediaActions.h
// What the media tab and the viewer do with one photo, video or audio
// (design U4 §4.4-4.5, WhatsApp 2.16's MediaTabView and ChatMediaPage menus):
// - ConfirmDelete: 2.16's question for its kind (DeletePhotoConfirm*,
//   DeleteVideoConfirm*, DeleteAudioConfirm*; delete / cancel) and then
//   DeleteMessage for me - "for everyone" stays the chat's menu (U3);
// - Open: the phone's app for the downloaded file (Launcher), as the chat's
//   bubbles do while Sup plays no video or audio itself;
// - Save: a copy into the phone's Saved Pictures (photos) or Videos;
// - Share: the phone's share UI with the file (DataTransferManager).
//
// UI thread only.
//

#pragma once

#include <functional>

#include "Data\rows.h"

namespace Sup
{
	namespace Services
	{
		class MediaActions
		{
		public:
			static void ConfirmDelete(const sup::data::MediaRow &row);
			static void Open(const sup::data::MediaRow &row);
			static void Save(const sup::data::MediaRow &row, std::function<void(bool saved)> done);
			static void Share(const sup::data::MediaRow &row);
		};
	}
}
