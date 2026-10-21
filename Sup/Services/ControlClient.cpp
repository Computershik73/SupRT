//
// ControlClient.cpp
//

#include "pch.h"
#include "Services\ControlClient.h"

using namespace Sup::Services;
namespace wire = sup::wire;

ControlClient::ControlClient(CoreLink &link)
	: _link(link), _nextReqId(0), _helloReqId(0), _ready(false)
{
	_link.SetSink([this](const std::string &bytes) { OnBytes(bytes); });
}

void ControlClient::Hello()
{
	_ready = false;
	_helloReqId = NextReqId();
	_link.Post(wire::encode(_helloReqId, wire::Hello()));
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
			break;
		}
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
