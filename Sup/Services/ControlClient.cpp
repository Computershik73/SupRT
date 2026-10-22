//
// ControlClient.cpp
//

#include "pch.h"
#include "Services\ControlClient.h"

using namespace Sup::Services;
namespace wire = sup::wire;

ControlClient::ControlClient(CoreLink &link)
	: _link(link), _nextReqId(0), _helloReqId(0), _selfTestReqId(0), _ready(false)
{
	_link.SetSink([this](const std::string &bytes) { OnBytes(bytes); });
}

void ControlClient::Hello()
{
	_ready = false;
	_helloReqId = NextReqId();
	_link.Post(wire::encode(_helloReqId, wire::Hello()));
}

void ControlClient::Login()
{
	Send(wire::Login());
}

void ControlClient::SetForeground(bool on)
{
	wire::SetForeground m;
	m.on = on;
	Send(m);
}

void ControlClient::Suspend()
{
	Send(wire::Suspend());
}

void ControlClient::Resume()
{
	Send(wire::Resume());
}

void ControlClient::SelfTest(std::function<void(const std::string &report)> done)
{
	if (_selfTestReqId != 0)
	{
		done("core: self-test running\n");
		return;
	}
	if (!_ready)
	{
		done("core: not ready\n");
		return;
	}
	_selfTestReqId = NextReqId();
	_selfTestDone = done;
	_link.Post(wire::encode(_selfTestReqId, wire::SelfTest()));
}

void ControlClient::FinishSelfTest(const std::string &report)
{
	// Reset before the call: done may start the next self-test.
	std::function<void(const std::string &)> done = _selfTestDone;
	_selfTestDone = nullptr;
	_selfTestReqId = 0;
	done(report);
}

void ControlClient::Fail(const std::string &why)
{
	_failure = why;
	Notify();
}

uint32_t ControlClient::NextReqId()
{
	if (++_nextReqId == 0)  // 0 is "no request": the core's own notifications
	{
		_nextReqId = 1;
	}
	return _nextReqId;
}

void ControlClient::OnBytes(const std::string &bytes)
{
	try
	{
		_buffer.append(bytes.data(), bytes.size());
		wire::Frame frame;
		while (_buffer.next(&frame))
		{
			OnFrame(frame);
		}
	}
	catch (const wire::Error &e)
	{
		// A frame we cannot read: Sup drops the connection and reconnects. In
		// process there is nothing to reconnect; the stream starts over.
		_buffer = wire::FrameBuffer();
		Fail(e.what());
	}
}

void ControlClient::OnFrame(const wire::Frame &frame)
{
	switch (frame.type)
	{
	case wire::Type::Reply:
		{
			wire::Reply reply;
			wire::decode(frame.body, reply);
			if (frame.reqId == _helloReqId)
			{
				_ready = reply.ok();
				if (!_ready)
				{
					Fail("handshake refused: " + reply.error);
				}
			}
			else if (frame.reqId == _selfTestReqId && _selfTestReqId != 0 && !reply.ok())
			{
				FinishSelfTest("core: " + reply.error + "\n");
			}
			break;
		}
	case wire::Type::SelfTestReport:
		if (frame.reqId == _selfTestReqId && _selfTestReqId != 0)
		{
			wire::SelfTestReport report;
			wire::decode(frame.body, report);
			FinishSelfTest(report.text);
		}
		break;
	case wire::Type::State:
		wire::decode(frame.body, _state);
		Notify();
		break;
	default:
		break;  // unknown frame types are ignored (Sup's rule)
	}
}

void ControlClient::Notify()
{
	if (StateChanged)
	{
		StateChanged();
	}
}
