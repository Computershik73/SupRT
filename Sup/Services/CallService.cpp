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
	: _client(client), _link(link), _audio(link), _video(link), _speakerAuto(false), _has(false), _acting(false), _hangupWanted(false),
	  _displayOn(false), _speakerOn(false), _proximityOn(false), _next(0)
{
}

void CallService::Start()
{
	_media.audio = &_audio;
	_media.video = &_video;
	_link.SetMediaSink(&_media);
	_video.SetChanged([this]() { Notify(); });
	_client.SubscribeCall([this](const wire::CallState &s) { OnState(s); });
}

void CallService::Place(const std::string &jid, bool video)
{
	if (Live())
	{
		return;
	}
	_state = wire::CallState();
	_state.jid = jid;
	_state.video = video;
	_state.sendingVideo = video;
	_state.phase = wire::CallPhase::Calling;
	_has = true;
	_acting = false;
	_hangupWanted = false;
	Apply();
	Notify();
	if (_showScreen)
	{
		_showScreen();
	}
	_client.StartCall(jid, video, [this, jid](const wire::Reply &r)
	{
		if (r.ok() || !_has || !_state.callId.empty() || _state.jid != jid)
		{
			return;
		}
		_state.phase = wire::CallPhase::Ended;  // the core refused it: no call to wait for
		_state.reason = "start_failed";
		Apply();
		Notify();
	});
}

void CallService::OnState(const wire::CallState &s)
{
	// The call hung up before its id came: ended in the core now; the screen
	// already says so.
	if (_hangupWanted && !s.incoming)
	{
		_hangupWanted = false;
		if (s.phase != wire::CallPhase::Ended)
		{
			_client.EndCall(s.callId);
		}
		return;
	}
	// A call that is not ours while ours is live (the core keeps one): ignored.
	if (Live() && !_state.callId.empty() && s.callId != _state.callId)
	{
		return;
	}
	_state = s;
	_has = true;
	_acting = false;
	Apply();
	Notify();
	if (s.incoming && s.phase == wire::CallPhase::Ringing && _showScreen)
	{
		_showScreen();
	}
}

void CallService::Apply()
{
	const sup::data::CallView v = sup::data::callView(_state, Format::NowMs());
	if ((v.audio || v.ringback) && !_state.callId.empty())
	{
		if (!_audio.Running())
		{
			_audio.Start(_state.callId);
			_audio.SetMuted(_state.muted);
		}
		_audio.SetRingback(v.ringback);
	}
	else if (_audio.Running())
	{
		_audio.Stop();
	}
	// Video: our camera while we send (the preview from dialling on), the
	// peer's pictures while the call lives; the speaker once it connects.
	const bool live = _state.phase != wire::CallPhase::Ended && !_state.callId.empty();
	if (live && _state.sendingVideo)
	{
		const bool started = _video.CameraStarted();
		_video.StartCamera(_state.callId, _video.Front());
		if (!started)
		{
			_client.SetCallOrientation(_state.callId, _video.CameraTurns());
		}
	}
	else
	{
		_video.StopCamera();
	}
	if (live)
	{
		_video.StartRemote(_state.callId);
	}
	else
	{
		_video.StopRemote();
	}
	const bool hasVideo = _state.video || _state.sendingVideo || _state.peerVideo;
	if (hasVideo && !_speakerAuto && (_state.phase == wire::CallPhase::Connecting || _state.phase == wire::CallPhase::Active))
	{
		_speakerAuto = true;
		if (_audio.SetSpeaker(true))
		{
			_speakerOn = true;
		}
	}
	// The screen off at the ear for as long as the call screen is up - dialling
	// and ringing too, as the phone's dialer - unless on the speaker.
	const bool atEar = _state.phase != wire::CallPhase::Ended && !_speakerOn;
	if (atEar != _proximityOn)
	{
		_proximityOn = atEar;
		Sup::Native::SetProximityScreenOff(atEar);
	}
	if (_state.phase == wire::CallPhase::Ended)
	{
		_speakerOn = false;
		_speakerAuto = false;
	}
	const bool keepOn = _state.phase != wire::CallPhase::Ended;
	if (keepOn != _displayOn)
	{
		try
		{
			if (_display == nullptr)
			{
				_display = ref new DisplayRequest();
			}
			if (keepOn)
			{
				_display->RequestActive();
			}
			else
			{
				_display->RequestRelease();
			}
			_displayOn = keepOn;
		}
		catch (Exception^)
		{
			OutputDebugStringW(L"CallService: the display request failed\n");
		}
	}
}

void CallService::Answer()
{
	if (!Live() || _acting || _state.callId.empty())
	{
		return;
	}
	_acting = true;
	_client.AcceptCall(_state.callId);
	if (_state.video)
	{
		_client.SetCallVideo(_state.callId, true);
	}
	Notify();
}

void CallService::Decline()
{
	if (!Live() || _acting || _state.callId.empty())
	{
		return;
	}
	_acting = true;
	_client.RejectCall(_state.callId);
	Notify();
}

void CallService::Hangup()
{
	if (!Live() || _acting)
	{
		return;
	}
	if (_state.callId.empty())
	{
		// Dialled, no id yet: it ends here now and in the core when the id comes.
		_hangupWanted = true;
		_state.phase = wire::CallPhase::Ended;
		_state.reason = "hangup";
		Apply();
		Notify();
		return;
	}
	_acting = true;
	_client.EndCall(_state.callId);
	Notify();
}

void CallService::SetMuted(bool muted)
{
	if (!Live() || _state.callId.empty())
	{
		return;
	}
	_client.SetCallMuted(_state.callId, muted);
	_audio.SetMuted(muted);
}

bool CallService::SetSpeaker(bool on)
{
	if (!_audio.SetSpeaker(on))
	{
		return false;
	}
	_speakerOn = on;
	Apply();  // the screen-off at the ear follows the speaker
	return true;
}

void CallService::SetVideo(bool on)
{
	if (!Live() || _state.callId.empty())
	{
		return;
	}
	_client.SetCallVideo(_state.callId, on);
}

void CallService::AnswerUpgrade(bool accept)
{
	if (!Live() || _state.callId.empty() || !_state.upgradeRequested)
	{
		return;
	}
	_client.AnswerVideoUpgrade(_state.callId, accept);
	if (accept)
	{
		_client.SetCallVideo(_state.callId, true);
	}
}

void CallService::SwitchCamera()
{
	if (!Live() || _state.callId.empty() || !_state.sendingVideo)
	{
		return;
	}
	_video.StartCamera(_state.callId, !_video.Front());
	_client.SetCallOrientation(_state.callId, _video.CameraTurns());
	Notify();
}

void CallService::ReplyWithText(const std::string &text)
{
	if (!Live())
	{
		return;
	}
	_client.SendText(_state.jid, text, 0);
	Decline();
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
