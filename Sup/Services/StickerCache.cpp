//
// StickerCache.cpp
//

#include "pch.h"
#include "Services\StickerCache.h"
#include "Data\utf.h"
#include "Services\AppHost.h"

#include "sup_core.h"

using namespace Sup::Services;
using namespace concurrency;

void StickerCache::Png(const std::string &webpPath, std::function<void(const std::string &png)> done)
{
	const std::wstring webp = sup::data::utf16(webpPath);
	const size_t slash = webp.find_last_of(L"\\/");
	const std::wstring name = slash == std::wstring::npos ? webp : webp.substr(slash + 1);
	const std::wstring dir = sup::data::utf16(AppHost::Current().LocalFolder()) + L"\\sup\\stickercache";
	const std::wstring png = dir + L"\\" + name + L".png";
	create_task([webp, dir, png]() -> bool
	{
		WIN32_FILE_ATTRIBUTE_DATA data;
		if (GetFileAttributesExW(png.c_str(), GetFileExInfoStandard, &data))
		{
			return true;
		}
		CreateDirectoryW(dir.c_str(), nullptr);
		return sup_image_webp_to_png(webp.c_str(), png.c_str()) == SUP_OK;
	}).then([png, done](task<bool> t)
	{
		bool ok = false;
		try
		{
			ok = t.get();
		}
		catch (...)
		{
		}
		done(ok ? sup::data::utf8(png.data(), png.size()) : std::string());
	}, task_continuation_context::use_current());
}
