//
// InProcCoreLink.cpp
//

#include "pch.h"
#include "Services\InProcCoreLink.h"

using namespace Sup::Services;

using namespace concurrency;
using namespace Platform;
using namespace Windows::ApplicationModel;
using namespace Windows::Storage;
using namespace Windows::UI::Core;

InProcCoreLink::InProcCoreLink(CoreDispatcher^ dispatcher)
	: _dispatcher(dispatcher), _core(nullptr), _opening(false), _mediaCore(nullptr), _mediaSink(nullptr)
{
}

void InProcCoreLink::Open(std::function<void(int result)> done)
{
	if (sup_core_abi() != SUP_CORE_ABI_VERSION)
	{
		done(SUP_E_ABI);
		return;
	}

	// Paths are read here, on the UI thread; the thread-pool task gets copies.
	std::wstring dataDir = ApplicationData::Current->LocalFolder->Path->Data();
	dataDir += L"\\sup";
	std::wstring caFile = Package::Current->InstalledLocation->Path->Data();
	caFile += L"\\cacert.pem";
	void *ctx = this;
	_opening = true;

	create_task([dataDir, caFile, ctx]() -> std::pair<int, sup_core *>
	{
		sup_core_config config = {};  // ABI 2: media stays NULL until the app takes calls
		config.size = sizeof(config);
		config.data_dir = dataDir.c_str();
		config.ca_file = caFile.c_str();
		config.log_categories = nullptr;
		config.media = &InProcCoreLink::OnMediaFromCore;  // calls on (voip spec §3.4)
		config.media_ctx = ctx;
		sup_core *core = nullptr;
		const int result = sup_core_open(&config, &InProcCoreLink::OnFrame, ctx, &core);
		return std::make_pair(result, core);
	}).then([this, done](std::pair<int, sup_core *> opened)
	{
		_opening = false;
		_core = opened.second;
		_mediaCore = _core;
		if (_core != nullptr)
		{
			for (size_t i = 0; i < _pending.size(); ++i)
			{
				sup_core_post(_core, reinterpret_cast<const unsigned char *>(_pending[i].data()),
					static_cast<unsigned>(_pending[i].size()));
			}
		}
		_pending.clear();
		done(opened.first);
		if (_closeAfterOpen)
		{
			std::function<void()> closed = _closeAfterOpen;
			_closeAfterOpen = nullptr;
			Close(closed);
		}
	}, task_continuation_context::use_current());
}

void InProcCoreLink::Close(std::function<void()> done)
{
	if (_opening)
	{
		_closeAfterOpen = done;
		return;
	}
	sup_core *core = _core;
	_core = nullptr;
	_mediaCore = nullptr;
	_pending.clear();
	if (core == nullptr)
	{
		done();
		return;
	}
	// sup_core_close joins the core's threads: off the UI thread. Every frame
	// it emitted before returning was queued on the dispatcher before done is.
	create_task([core]()
	{
		sup_core_close(core);
	}).then([done]()
	{
		done();
	}, task_continuation_context::use_current());
}

void InProcCoreLink::Post(const std::string &frame)
{
	if (_core == nullptr)
	{
		_pending.push_back(frame);
		return;
	}
	sup_core_post(_core, reinterpret_cast<const unsigned char *>(frame.data()), static_cast<unsigned>(frame.size()));
}

bool InProcCoreLink::PostMedia(unsigned kind, const std::string &callId, const unsigned char *data, unsigned len,
	unsigned arg)
{
	sup_core *core = _mediaCore;
	return core != nullptr && sup_core_media_post(core, kind, callId.c_str(), data, len, arg) == SUP_OK;
}

void SUP_CALL InProcCoreLink::OnMediaFromCore(void *ctx, unsigned kind, const char *callId,
	const unsigned char *data, unsigned len, unsigned arg)
{
	// The core's media thread: as OnFrame, nothing may escape into the core.
	try
	{
		MediaSink *sink = static_cast<InProcCoreLink *>(ctx)->_mediaSink;
		if (sink != nullptr)
		{
			sink->OnMedia(kind, callId, data, len, arg);
		}
	}
	catch (...)
	{
	}
}

void SUP_CALL InProcCoreLink::OnFrame(void *ctx, const unsigned char *frame, unsigned len)
{
	// The core's dispatch thread: copy, hand over, return at once. Nothing may
	// escape into the core's frames - they are llvm-mingw's, an MSVC or WinRT
	// exception there is undefined (the window is gone while the app shuts
	// down, std::bad_alloc): the frame is dropped instead, as a closed pipe
	// would drop it.
	try
	{
		auto self = static_cast<InProcCoreLink *>(ctx);
		std::string bytes(reinterpret_cast<const char *>(frame), len);
		self->_dispatcher->RunAsync(CoreDispatcherPriority::Normal, ref new DispatchedHandler([self, bytes]()
		{
			if (self->_sink)
			{
				self->_sink(bytes);
			}
		}));
	}
	catch (...)
	{
		OutputDebugStringW(L"InProcCoreLink: a frame from the core was dropped\n");
	}
}
