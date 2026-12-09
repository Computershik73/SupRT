//
// StickerCache.h
// Stickers as WinRT 8.1 can draw them: a sticker is WebP, which it does not
// decode, so the core's sup_image_webp_to_png makes a PNG (the first frame of
// an animated one) on a worker thread, kept in LocalFolder\sup\stickercache
// under the WebP's own file name - the bubble and the sticker keyboard ask
// for the same file and find it made. done(the PNG's path, UTF-8) on the UI
// thread; "" when it could not be made.
//
// shortcut: the cache is never trimmed (a sticker's PNG is some 50 KB); trim
// it by age if it shows in the phone's storage.
//
// UI thread only.
//

#pragma once

#include <functional>
#include <string>

namespace Sup
{
	namespace Services
	{
		class StickerCache
		{
		public:
			static void Png(const std::string &webpPath, std::function<void(const std::string &png)> done);
		};
	}
}
