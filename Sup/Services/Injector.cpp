//
// Injector.cpp
//

#include "pch.h"
#include "Services\Injector.h"

using namespace Sup::Services;

using namespace concurrency;
using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Networking;
using namespace Windows::Networking::Sockets;
using namespace Windows::Storage::Streams;
using namespace Windows::UI::Xaml;

namespace
{
	std::string Hresult(Exception^ ex)
	{
		char buf[16];
		sprintf_s(buf, "0x%08x", unsigned(ex->HResult));
		return buf;
	}
}

Injector::Injector(const std::vector<sup::data::Command> &commands, Say say, Done done)
	: _run(commands), _reported(0), _connected(false), _over(false), _say(say), _done(done),
	  _writes(task_from_result())
{
}

void Injector::Start()
{
	std::weak_ptr<Injector> weak = shared_from_this();
	_timer = ref new DispatcherTimer();
	TimeSpan tick;
	tick.Duration = sup::data::CommandRun::kTickMs * 10000LL;
	_timer->Interval = tick;
	_timer->Tick += ref new EventHandler<Object^>([weak](Object^, Object^)
	{
		std::shared_ptr<Injector> self = weak.lock();
		if (self && !self->_over)
		{
			self->Type(self->_run.onTick());
			self->Report();
		}
	});
	_timer->Start();

	_say("connecting to CMD Injector, 127.0.0.1:23");
	_socket = ref new StreamSocket();
	std::shared_ptr<Injector> self = shared_from_this();
	create_task(_socket->ConnectAsync(ref new HostName("127.0.0.1"), "23")).then([self](task<void> t)
	{
		try
		{
			t.get();
		}
		catch (Exception^ ex)
		{
			self->Finish(false, "no connection to 127.0.0.1:23 (" + Hresult(ex) + "): is CMD Injector running?");
			return;
		}
		if (self->_over)
		{
			return;
		}
		self->_connected = true;
		self->_say("connected");
		self->_reader = ref new DataReader(self->_socket->InputStream);
		self->_reader->InputStreamOptions = InputStreamOptions::Partial;
		self->Read();
	});
}

void Injector::Stop()
{
	Finish(false, "stopped");
}

void Injector::Read()
{
	std::shared_ptr<Injector> self = shared_from_this();
	create_task(_reader->LoadAsync(4096)).then([self](task<unsigned> t)
	{
		unsigned n = 0;
		try
		{
			n = t.get();
		}
		catch (Exception^ ex)
		{
			self->Finish(false, "read failed (" + Hresult(ex) + ")");
			return;
		}
		if (self->_over)
		{
			return;
		}
		if (n == 0)
		{
			self->Finish(false, "CMD Injector closed the connection");
			return;
		}
		std::string bytes(n, '\0');
		self->_reader->ReadBytes(ArrayReference<unsigned char>(reinterpret_cast<unsigned char *>(&bytes[0]), n));
		std::string replies;
		self->_telnet.feed(bytes, &self->_text, &replies);
		if (!replies.empty())
		{
			self->Write(replies);
		}
		self->Type(self->_run.onText(self->_text));
		self->Report();
		if (!self->_over)
		{
			self->Read();
		}
	});
}

void Injector::Write(const std::string &bytes)
{
	DataWriter^ w = ref new DataWriter();
	w->WriteBytes(ArrayReference<unsigned char>(reinterpret_cast<unsigned char *>(const_cast<char *>(bytes.data())),
		unsigned(bytes.size())));
	IBuffer^ buffer = w->DetachBuffer();
	std::shared_ptr<Injector> self = shared_from_this();
	_writes = _writes.then([self, buffer]() -> task<void>
	{
		if (self->_over)
		{
			return task_from_result();
		}
		return create_task(self->_socket->OutputStream->WriteAsync(buffer)).then([](unsigned) {});
	}).then([self](task<void> t)
	{
		try
		{
			t.get();
		}
		catch (Exception^ ex)
		{
			self->Finish(false, "write failed (" + Hresult(ex) + ")");
		}
	});
}

void Injector::Type(const std::vector<std::string> &lines)
{
	for (size_t i = 0; i < lines.size(); ++i)
	{
		if (!_connected)
		{
			continue;  // the console's probes before the connection: CommandRun asks again
		}
		// The markers are bookkeeping; the commands are what the user must see.
		if (lines[i].compare(0, 8, "echo SUP") != 0)
		{
			_say("> " + lines[i]);
		}
		Write(lines[i] + "\r\n");
	}
}

void Injector::Report()
{
	const std::vector<sup::data::Finished> &finished = _run.finished();
	for (; _reported < finished.size(); ++_reported)
	{
		const sup::data::Finished &f = finished[_reported];
		_say(f.output + "= code " + std::to_string(f.code));
	}
	if (_run.state() == sup::data::CommandRun::Done)
	{
		Finish(true, "done");
	}
	else if (_run.state() == sup::data::CommandRun::Failed)
	{
		Finish(false, _run.failure());
	}
}

void Injector::Finish(bool ok, const std::string &why)
{
	if (_over)
	{
		return;
	}
	_over = true;
	_timer->Stop();
	_say(why);
	delete _socket;  // Close(): ends a pending connect or read
	_socket = nullptr;
	Done done = _done;  // the owner may drop its last pointer to this in it
	done(ok);
}

namespace
{
	// Probe's one answer: whichever comes first, the connect or the timer.
	struct ProbeState
	{
		ProbeState() : answered(false) {}
		bool answered;
		StreamSocket^ socket;
		DispatcherTimer^ timer;
		std::function<void(bool)> done;

		void Answer(bool reachable)
		{
			if (answered)
			{
				return;
			}
			answered = true;
			timer->Stop();
			timer = nullptr;  // its handler holds this state: the cycle ends here
			delete socket;    // Close(): a connect still pending ends too
			socket = nullptr;
			done(reachable);
		}
	};
}

void Injector::Probe(std::function<void(bool reachable)> done)
{
	std::shared_ptr<ProbeState> state = std::make_shared<ProbeState>();
	state->done = done;
	state->timer = ref new DispatcherTimer();
	TimeSpan wait;
	wait.Duration = 3 * 10000000LL;
	state->timer->Interval = wait;
	state->timer->Tick += ref new EventHandler<Object^>([state](Object^, Object^) { state->Answer(false); });
	state->timer->Start();
	state->socket = ref new StreamSocket();
	create_task(state->socket->ConnectAsync(ref new HostName("127.0.0.1"), "23")).then([state](task<void> t)
	{
		bool ok = true;
		try
		{
			t.get();
		}
		catch (Exception^)
		{
			ok = false;
		}
		state->Answer(ok);
	});
}
