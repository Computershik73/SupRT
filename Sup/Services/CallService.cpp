//
// CallService.cpp
//

#include "pch.h"
#include "Services\CallService.h"

#include "Data\callview.h"
#include "Platform\Proximity.h"
#include "Services\Format.h"

using namespace Sup::Services;

using namespace Platform;
using namespace Windows::System::Display;

namespace wire = sup::wire;

CallService::CallService(ControlClient &client, InProcCoreLink &link)
	: _client(client), _link(link), _audio(link), _video(link), _flow(*this), _next(0)
{
}

void CallService::Start()
{
	_media.audio = &_audio;
	_media.video = &_video;
	_link.SetMediaSink(&_media);
	_video.SetChanged([this]() { Notify(); });
	_flow.setTrace([](const std::string &line) { CallAudio::Note("hsm call: " + line); });
	_flow.start();
	_client.SubscribeCall([this](const wire::CallState &s)
	{
		_flow.core(s);
		Changed();
	});
}

void CallService::Place(const std::string &jid, bool video)
{
	_flow.place(jid, video);
	Changed();
}

void CallService::Apply()
{
	// What follows from the snapshot alone: the sound, our camera, the peer's video.
	const wire::CallState *s = _flow.current();
	if (s == nullptr)
	{
		return;
	}
	const sup::data::CallView v = sup::data::callView(*s, Format::NowMs());
	if ((v.audio || v.ringback) && !s->callId.empty())
	{
		if (!_audio.Running())
		{
			_audio.Start(s->callId);
			_audio.SetMuted(s->muted);
		}
		_audio.SetRingback(v.ringback);
	}
	else if (_audio.Running())
	{
		_audio.Stop();
	}
	// Our camera while we send (the preview from dialling on), the peer's
	// pictures while the call lives.
	const bool live = s->phase != wire::CallPhase::Ended && !s->callId.empty();
	if (live && s->sendingVideo)
	{
		const bool started = _video.CameraStarted();
		_video.StartCamera(s->callId, _video.Front());
		if (!started)
		{
			_client.SetCallOrientation(s->callId, _video.CameraTurns());
		}
	}
	else
	{
		_video.StopCamera();
	}
	if (live)
	{
		_video.StartRemote(s->callId);
	}
	else
	{
		_video.StopRemote();
	}
}

void CallService::Answer()
{
	_flow.answer();
	Changed();
}

void CallService::Decline()
{
	_flow.decline();
	Changed();
}

void CallService::Hangup()
{
	_flow.hangup();
	Changed();
}

void CallService::SetMuted(bool muted)
{
	_flow.setMuted(muted);
}

bool CallService::SetSpeaker(bool on)
{
	_flow.setSpeaker(on);
	return _flow.speaker() == on;
}

void CallService::SetVideo(bool on)
{
	_flow.setVideo(on);
}

void CallService::AnswerUpgrade(bool accept)
{
	_flow.answerUpgrade(accept);
}

void CallService::SwitchCamera()
{
	_flow.switchCamera();
	Changed();
}

void CallService::ReplyWithText(const std::string &text)
{
	_flow.replyWithText(text);
	Changed();
}

// ---- CallFlow's ports

void CallService::startCall(const std::string &jid, bool video)
{
	_client.StartCall(jid, video, [this, jid](const wire::Reply &r)
	{
		if (!r.ok())
		{
			_flow.placeFailed(jid);  // the core refused it: no call to wait for
			Changed();
		}
	});
}

void CallService::acceptCall(const std::string &callId)
{
	_client.AcceptCall(callId);
}

void CallService::rejectCall(const std::string &callId)
{
	_client.RejectCall(callId);
}

void CallService::endCall(const std::string &callId)
{
	_client.EndCall(callId);
}

void CallService::setMuted(const std::string &callId, bool muted)
{
	_client.SetCallMuted(callId, muted);
	_audio.SetMuted(muted);
}

void CallService::setVideo(const std::string &callId, bool on)
{
	_client.SetCallVideo(callId, on);
}

void CallService::answerUpgrade(const std::string &callId, bool accept)
{
	_client.AnswerVideoUpgrade(callId, accept);
}

void CallService::switchCamera(const std::string &callId)
{
	_video.StartCamera(callId, !_video.Front());
	_client.SetCallOrientation(callId, _video.CameraTurns());
}

void CallService::sendText(const std::string &jid, const std::string &text)
{
	_client.SendText(jid, text, 0);
}

bool CallService::setSpeaker(bool on)
{
	return _audio.SetSpeaker(on);
}

void CallService::keepScreen(bool on)
{
	try
	{
		if (_display == nullptr)
		{
			_display = ref new DisplayRequest();
		}
		if (on)
		{
			_display->RequestActive();
		}
		else
		{
			_display->RequestRelease();
		}
	}
	catch (Exception^)
	{
		OutputDebugStringW(L"CallService: the display request failed\n");
	}
}

void CallService::screenOffAtEar(bool on)
{
	Sup::Native::SetProximityScreenOff(on);
}

void CallService::showScreen()
{
	if (_showScreen)
	{
		_showScreen();
	}
}

int CallService::Subscribe(std::function<void()> fn)
{
	_subscribers.push_back(std::make_pair(++_next, fn));
	return _next;
}

void CallService::Unsubscribe(int id)
{
	for (size_t i = 0; i < _subscribers.size(); ++i)
	{
		if (_subscribers[i].first == id)
		{
			_subscribers.erase(_subscribers.begin() + i);
			return;
		}
	}
}

void CallService::Notify()
{
	// A copy: a subscriber may unsubscribe from inside.
	std::vector<std::pair<int, std::function<void()> > > subscribers = _subscribers;
	for (size_t i = 0; i < subscribers.size(); ++i)
	{
		subscribers[i].second();
	}
}
