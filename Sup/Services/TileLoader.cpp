//
// TileLoader.cpp
//

#include "pch.h"
#include "Services\TileLoader.h"
#include "Data\utf.h"
#include "sup_core.h"

#include <mutex>
#include <string>

using namespace concurrency;
using namespace Platform;
using namespace Windows::UI::Core;
using Sup::Services::TileLoader;
using sup::data::TileKey;

namespace
{
	const int kThreads = 2;
	const ULONGLONG kFreshMs = 7ULL * 24 * 3600 * 1000;  // a week: OSM's policy for its servers; OSM France says nothing

	ULONGLONG NowMs()
	{
		FILETIME t;
		GetSystemTimeAsFileTime(&t);
		return ((static_cast<ULONGLONG>(t.dwHighDateTime) << 32) | t.dwLowDateTime) / 10000;
	}

	std::wstring Name(const TileKey &k)
	{
		return std::to_wstring(k.z) + L"-" + std::to_wstring(k.x) + L"-" + std::to_wstring(k.y) + L".png";
	}
}

struct TileLoader::State
{
	std::mutex lock;  // queue, running, closed
	sup::data::TileQueue queue;
	int running;
	bool closed;
	CoreDispatcher^ dispatcher;
	Arrived arrived;  // UI thread only
	std::wstring dir;
	std::wstring caFile;

	State() : running(0), closed(false) {}
};

namespace
{
	// The tile in the cache, fresh, or fetched into it now. A worker's thread.
	bool Fetch(const TileLoader::State &s, const TileKey &k)
	{
		const std::wstring path = s.dir + L"\\" + Name(k);
		WIN32_FILE_ATTRIBUTE_DATA a;
		if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a))
		{
			const ULONGLONG written = ((static_cast<ULONGLONG>(a.ftLastWriteTime.dwHighDateTime) << 32) | a.ftLastWriteTime.dwLowDateTime) / 10000;
			if (NowMs() - written < kFreshMs)
			{
				return true;
			}
		}
		// HOT's style from OSM France, not tile.openstreetmap.org: an ISP here holds TLS handshakes with
		// OSM's Fastly addresses for 8-10 s or drops them (measured with curl past the PC's tunnel and by
		// Self-test's osm-tls, 2026-11-27), OSM France's take 0.2 s. One host: the core keeps its connections.
		const std::string url = "https://a.tile.openstreetmap.fr/hot/" + std::to_string(k.z) + "/" + std::to_string(k.x) + "/" +
			std::to_string(k.y) + ".png";
		const std::wstring part = path + L".part";
		const ULONGLONG start = GetTickCount64();
		// OSM France's terms for a mobile app: a full User-Agent naming it.
		const int r = sup_http_get(url.c_str(), "Sup-WindowsPhone/0.1", s.caFile.c_str(), part.c_str());
		if (r != SUP_OK || !MoveFileExW(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
		{
			DeleteFileW(part.c_str());
			// Said aloud: a map of empty tiles has to be explained.
			OutputDebugStringA(("TileLoader: " + url + " failed, code " + std::to_string(r) + ", " +
				std::to_string(GetTickCount64() - start) + " ms\n").c_str());
			return false;
		}
		return true;
	}

	// One of the threads: tiles until none is wanted.
	void Work(std::shared_ptr<TileLoader::State> s)
	{
		for (;;)
		{
			TileKey k;
			{
				std::lock_guard<std::mutex> hold(s->lock);
				if (s->closed || !s->queue.next(&k))
				{
					--s->running;
					return;
				}
			}
			const bool ok = Fetch(*s, k);
			{
				std::lock_guard<std::mutex> hold(s->lock);
				s->queue.done(k, ok, static_cast<int64_t>(NowMs()));
			}
			if (ok)
			{
				String^ uri = ref new String((L"ms-appdata:///temp/tiles-hot/" + Name(k)).c_str());
				s->dispatcher->RunAsync(CoreDispatcherPriority::Normal, ref new DispatchedHandler([s, k, uri]()
				{
					if (!s->closed)  // closed is written on this thread too
					{
						s->arrived(k, uri);
					}
				}));
			}
		}
	}
}

TileLoader::TileLoader(Arrived arrived)
	: _state(std::make_shared<State>())
{
	_state->arrived = arrived;
	_state->dispatcher = CoreWindow::GetForCurrentThread()->Dispatcher;
	_state->dir = std::wstring(Windows::Storage::ApplicationData::Current->TemporaryFolder->Path->Data()) + L"\\tiles-hot";  // a folder a style: the first ones were OSM's own
	_state->caFile = std::wstring(Windows::ApplicationModel::Package::Current->InstalledLocation->Path->Data()) + L"\\cacert.pem";
	CreateDirectoryW(_state->dir.c_str(), nullptr);  // there already: fine
}

TileLoader::~TileLoader()
{
	std::lock_guard<std::mutex> hold(_state->lock);
	_state->closed = true;
}

void TileLoader::Want(const std::vector<TileKey> &keys)
{
	int start = 0;
	{
		std::lock_guard<std::mutex> hold(_state->lock);
		_state->queue.want(keys, static_cast<int64_t>(NowMs()));
		start = (std::min)(kThreads - _state->running, static_cast<int>(keys.size()));
		_state->running += (std::max)(start, 0);
	}
	std::shared_ptr<State> s = _state;
	for (int i = 0; i < start; ++i)
	{
		create_task([s]() { Work(s); });
	}
}
