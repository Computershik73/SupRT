//
// PipeCoreLink.cpp
//

#include "pch.h"
#include "Services\PipeCoreLink.h"

#include "sup_core.h"
#include "wire\wire.h"

using namespace Sup::Services;

using namespace concurrency;
using namespace Windows::Storage;
using namespace Windows::UI::Core;

namespace
{
	const wchar_t *const kPipeLeaf = L"SupRT.ui";

	bool IsHello(const std::string &frame)
	{
		try
		{
			sup::wire::FrameBuffer buffer;
			buffer.append(frame.data(), frame.size());
			sup::wire::Frame f;
			return buffer.next(&f) && f.type == sup::wire::Type::Hello;
		}
		catch (...)
		{
			return false;
		}
	}
}

PipeCoreLink::PipeCoreLink(CoreDispatcher^ dispatcher)
	: _dispatcher(dispatcher)
{
}

void PipeCoreLink::Open(std::function<void(int result)> done)
{
	// The path is read here, on the UI thread; the task gets a copy. supd
	// reads the announce file from the data folder it was installed with.
	std::wstring announce = ApplicationData::Current->LocalFolder->Path->Data();
	announce += L"\\sup\\ui\\ui.pipe";
	Native::PipeServer *server = &_server;
	PipeCoreLink *self = this;

	create_task([announce, server, self]() -> int
	{
		const std::wstring name = Native::PipeServer::LocalNamespace() + kPipeLeaf;
		const bool ok = server->Listen(name, announce, [self](const std::string &frame) { self->OnFrame(frame); });
		return ok ? SUP_OK : SUP_E_IO;
	}).then([done](int result)
	{
		done(result);
	}, task_continuation_context::use_current());
}

void PipeCoreLink::Post(const std::string &frame)
{
	// Both only queue: the pipe's thread writes.
	if (IsHello(frame))
	{
		_server.Greet(frame);
	}
	else
	{
		_server.Send(frame);
	}
}

void PipeCoreLink::OnFrame(const std::string &frame)
{
	// The pipe's thread: copy, hand over, return. Nothing may escape into the
	// pipe's loop - a frame that cannot be handed over is dropped.
	try
	{
		PipeCoreLink *self = this;
		std::string bytes(frame);
		_dispatcher->RunAsync(CoreDispatcherPriority::Normal, ref new DispatchedHandler([self, bytes]()
		{
			if (self->_sink)
			{
				self->_sink(bytes);
			}
		}));
	}
	catch (...)
	{
		OutputDebugStringW(L"PipeCoreLink: a frame from the daemon was dropped\n");
	}
}
