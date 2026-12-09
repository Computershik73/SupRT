//
// ControlClient.cpp
//

#include "pch.h"
#include "Services\ControlClient.h"

using namespace Sup::Services;
namespace wire = sup::wire;

ControlClient::ControlClient(CoreLink &link)
	: _link(link), _nextReqId(0), _helloReqId(0), _selfTestReqId(0), _syncFrames(0), _nextSubscription(0), _ready(false)
{
	_link.SetSink([this](const std::string &bytes) { OnBytes(bytes); });
}

void ControlClient::Hello()
{
	_ready = false;
	_helloReqId = NextReqId();
	_link.Post(wire::encode(_helloReqId, wire::Hello()));
}

void ControlClient::Relink()
{
	_buffer = wire::FrameBuffer();
	_failure.clear();
	std::map<uint32_t, std::function<void(const wire::Reply &)> > pending;
	pending.swap(_pending);
	// Hello before the refusals: a callback may send its request again, and the
	// new core must hear the handshake first.
	Hello();
	wire::Reply refused;
	refused.code = wire::ErrorCode::Failed;
	refused.error = "core switched";
	for (auto it = pending.begin(); it != pending.end(); ++it)
	{
		if (it->second)
		{
			it->second(refused);
		}
	}
	if (_selfTestReqId != 0)
	{
		FinishSelfTest("core: core switched\n");
	}
}

void ControlClient::Login()
{
	Send(wire::Login());
}

void ControlClient::Logout()
{
	Send(wire::Logout());
}

void ControlClient::FetchAvatar(const std::string &jid)
{
	wire::FetchAvatar m;
	m.jid = jid;
	Send(m);
}

void ControlClient::MarkRead(const std::string &jid)
{
	wire::MarkRead m;
	m.jid = jid;
	Send(m);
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

void ControlClient::RequestPairingCode(const std::string &phone, std::function<void(const wire::Reply &)> done)
{
	wire::RequestPairingCode m;
	m.phone = phone;
	const uint32_t reqId = NextReqId();
	Request(wire::encode(reqId, m), reqId, done);
}

void ControlClient::NetworkChanged(bool up)
{
	wire::NetworkChanged m;
	m.up = up;
	Send(m);
}

void ControlClient::SendText(const std::string &jid, const std::string &text, int64_t quotedMsgId)
{
	wire::SendText m;
	m.jid = jid;
	m.text = text;
	m.quotedMsgId = quotedMsgId;
	Send(m);
}

void ControlClient::SendMedia(const std::string &jid, const std::string &path, int type, const std::string &caption)
{
	wire::SendMedia m;
	m.jid = jid;
	m.path = path;
	m.type = type;
	m.caption = caption;
	Send(m);
}

void ControlClient::DeleteMessage(int64_t msgId, bool forEveryone)
{
	wire::DeleteMessage m;
	m.msgId = msgId;
	m.forEveryone = forEveryone;
	Send(m);
}

void ControlClient::React(int64_t msgId, const std::string &emoji)
{
	wire::React m;
	m.msgId = msgId;
	m.emoji = emoji;
	Send(m);
}

void ControlClient::SetActiveChat(const std::string &jid)
{
	wire::SetActiveChat m;
	m.jid = jid;
	Send(m);
}

void ControlClient::FetchHistory(const std::string &jid)
{
	wire::FetchHistory m;
	m.jid = jid;
	Send(m);
}

void ControlClient::DownloadMedia(int64_t msgId)
{
	wire::DownloadMedia m;
	m.msgId = msgId;
	Send(m);
}

void ControlClient::CancelDownload(int64_t msgId)
{
	wire::CancelDownload m;
	m.msgId = msgId;
	Send(m);
}

void ControlClient::FetchProfile(const std::string &jid)
{
	wire::FetchProfile m;
	m.jid = jid;
	Send(m);
}

void ControlClient::UpdateProfile(int field, const std::string &value)
{
	wire::UpdateProfile m;
	m.field = static_cast<uint8_t>(field);
	m.value = value;
	Send(m);
}

int ControlClient::SubscribeProfile(std::function<void(const wire::Profile &)> fn)
{
	return Add(_profileSubscribers, fn);
}

void ControlClient::UnsubscribeProfile(int id)
{
	Remove(_profileSubscribers, id);
}

void ControlClient::CreateGroup(const std::string &subject, const std::vector<std::string> &participants,
	std::function<void(const wire::Reply &)> done)
{
	wire::CreateGroup m;
	m.subject = subject;
	m.participants = participants;
	const uint32_t reqId = NextReqId();
	Request(wire::encode(reqId, m), reqId, done);
}

void ControlClient::SendLocation(const std::string &jid, int64_t latE7, int64_t lonE7, const std::string &name,
	const std::string &address)
{
	wire::SendLocation m;
	m.jid = jid;
	m.latE7 = latE7;
	m.lonE7 = lonE7;
	m.name = name;
	m.address = address;
	Send(m);
}

void ControlClient::SendContact(const std::string &jid, const std::string &name, const std::string &vcard)
{
	wire::SendContact m;
	m.jid = jid;
	m.name = name;
	m.vcard = vcard;
	Send(m);
}

void ControlClient::ClearCalls()
{
	Send(wire::ClearCalls());
}

void ControlClient::PostStatus(const std::string &text, std::function<void(const wire::Reply &)> done)
{
	wire::PostStatus m;
	m.text = text;
	const uint32_t reqId = NextReqId();
	Request(wire::encode(reqId, m), reqId, done);
}

void ControlClient::GroupAction(const std::string &jid, int action, const std::string &value,
	const std::vector<std::string> &participants, std::function<void(const wire::Reply &)> done)
{
	wire::GroupAction m;
	m.jid = jid;
	m.action = static_cast<uint8_t>(action);
	m.value = value;
	m.participants = participants;
	const uint32_t reqId = NextReqId();
	Request(wire::encode(reqId, m), reqId, done);
}

void ControlClient::ChatAction(const std::string &jid, int action, int64_t value,
	std::function<void(const wire::Reply &)> done)
{
	wire::ChatAction m;
	m.jid = jid;
	m.action = static_cast<uint8_t>(action);
	m.value = value;
	const uint32_t reqId = NextReqId();
	Request(wire::encode(reqId, m), reqId, done);
}

void ControlClient::StarMessage(int64_t msgId, bool on, std::function<void(const wire::Reply &)> done)
{
	wire::StarMessage m;
	m.msgId = msgId;
	m.on = on;
	const uint32_t reqId = NextReqId();
	Request(wire::encode(reqId, m), reqId, done);
}

void ControlClient::EditContact(const std::string &jid, const std::string &firstName, const std::string &fullName,
	std::function<void(const wire::Reply &)> done)
{
	wire::EditContact m;
	m.jid = jid;
	m.firstName = firstName;
	m.fullName = fullName;
	const uint32_t reqId = NextReqId();
	Request(wire::encode(reqId, m), reqId, done);
}

void ControlClient::StartCall(const std::string &jid, bool video, std::function<void(const wire::Reply &)> done)
{
	wire::StartCall m;
	m.jid = jid;
	m.video = video;
	const uint32_t reqId = NextReqId();
	Request(wire::encode(reqId, m), reqId, done);
}

void ControlClient::AcceptCall(const std::string &callId)
{
	wire::AcceptCall m;
	m.callId = callId;
	Send(m);
}

void ControlClient::RejectCall(const std::string &callId)
{
	wire::RejectCall m;
	m.callId = callId;
	Send(m);
}

void ControlClient::EndCall(const std::string &callId)
{
	wire::EndCall m;
	m.callId = callId;
	Send(m);
}

void ControlClient::SetCallMuted(const std::string &callId, bool muted)
{
	wire::SetCallMuted m;
	m.callId = callId;
	m.muted = muted;
	Send(m);
}

void ControlClient::SetCallVideo(const std::string &callId, bool on)
{
	wire::SetCallVideo m;
	m.callId = callId;
	m.on = on;
	Send(m);
}

void ControlClient::AnswerVideoUpgrade(const std::string &callId, bool accept)
{
	wire::AnswerVideoUpgrade m;
	m.callId = callId;
	m.accept = accept;
	Send(m);
}

void ControlClient::SetCallOrientation(const std::string &callId, int quarterTurns)
{
	wire::SetCallOrientation m;
	m.callId = callId;
	m.quarterTurns = static_cast<uint8_t>(quarterTurns & 3);
	Send(m);
}

int ControlClient::SubscribeCall(std::function<void(const wire::CallState &)> fn)
{
	return Add(_callSubscribers, fn);
}

void ControlClient::UnsubscribeCall(int id)
{
	Remove(_callSubscribers, id);
}

void ControlClient::SubscribeTile(std::function<void(const wire::TileState &)> fn)
{
	Add(_tileSubscribers, fn);
}

void ControlClient::Thumbnail(int64_t msgId)
{
	wire::Thumbnail m;
	m.msgId = msgId;
	Send(m);
}

int ControlClient::SubscribeThumb(std::function<void(int64_t, const std::string &)> fn)
{
	return Add(_thumbSubscribers, fn);
}

void ControlClient::UnsubscribeThumb(int id)
{
	Remove(_thumbSubscribers, id);
}

int ControlClient::SubscribeProgress(std::function<void(int64_t, int64_t, int64_t)> fn)
{
	return Add(_progressSubscribers, fn);
}

void ControlClient::UnsubscribeProgress(int id)
{
	Remove(_progressSubscribers, id);
}

int ControlClient::SubscribePresence(std::function<void(const wire::Presence &)> fn)
{
	return Add(_presenceSubscribers, fn);
}

void ControlClient::UnsubscribePresence(int id)
{
	Remove(_presenceSubscribers, id);
}

void ControlClient::Request(const std::string &frame, uint32_t reqId, std::function<void(const wire::Reply &)> done)
{
	_pending[reqId] = done;
	_link.Post(frame);
}

int ControlClient::Subscribe(std::function<void()> fn)
{
	_subscribers.push_back(std::make_pair(++_nextSubscription, fn));
	return _nextSubscription;
}

void ControlClient::Unsubscribe(int id)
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

int ControlClient::SubscribeChanged(std::function<void(int64_t, const std::vector<int64_t> &)> fn)
{
	_changedSubscribers.push_back(std::make_pair(++_nextSubscription, fn));
	return _nextSubscription;
}

void ControlClient::UnsubscribeChanged(int id)
{
	for (size_t i = 0; i < _changedSubscribers.size(); ++i)
	{
		if (_changedSubscribers[i].first == id)
		{
			_changedSubscribers.erase(_changedSubscribers.begin() + i);
			return;
		}
	}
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
			else
			{
				auto it = _pending.find(frame.reqId);
				if (it != _pending.end())
				{
					std::function<void(const wire::Reply &)> done = it->second;
					_pending.erase(it);  // before the call: done may send the next request
					if (done)
					{
						done(reply);
					}
				}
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
	case wire::Type::Changed:
		{
			wire::Changed changed;
			wire::decode(frame.body, changed);
			// A copy: a subscriber may unsubscribe (or subscribe) from inside.
			std::vector<std::pair<int, std::function<void(int64_t, const std::vector<int64_t> &)> > > subscribers =
				_changedSubscribers;
			for (size_t i = 0; i < subscribers.size(); ++i)
			{
				subscribers[i].second(changed.seq, changed.chats);
			}
			break;
		}
	case wire::Type::Profile:
		{
			wire::Profile profile;
			wire::decode(frame.body, profile);
			std::vector<std::pair<int, std::function<void(const wire::Profile &)> > > subscribers = _profileSubscribers;
			for (size_t i = 0; i < subscribers.size(); ++i)
			{
				subscribers[i].second(profile);
			}
			break;
		}
	case wire::Type::ThumbData:
		{
			wire::ThumbData thumb;
			wire::decode(frame.body, thumb);
			// Copies, as above: a subscriber may unsubscribe from inside.
			std::vector<std::pair<int, std::function<void(int64_t, const std::string &)> > > subscribers =
				_thumbSubscribers;
			for (size_t i = 0; i < subscribers.size(); ++i)
			{
				subscribers[i].second(thumb.msgId, thumb.jpeg);
			}
			break;
		}
	case wire::Type::Progress:
		{
			wire::Progress progress;
			wire::decode(frame.body, progress);
			std::vector<std::pair<int, std::function<void(int64_t, int64_t, int64_t)> > > subscribers =
				_progressSubscribers;
			for (size_t i = 0; i < subscribers.size(); ++i)
			{
				subscribers[i].second(progress.msgId, progress.done, progress.total);
			}
			break;
		}
	case wire::Type::Presence:
		{
			wire::Presence presence;
			wire::decode(frame.body, presence);
			std::vector<std::pair<int, std::function<void(const wire::Presence &)> > > subscribers =
				_presenceSubscribers;
			for (size_t i = 0; i < subscribers.size(); ++i)
			{
				subscribers[i].second(presence);
			}
			break;
		}
	case wire::Type::CallState:
		{
			wire::CallState call;
			wire::decode(frame.body, call);
			std::vector<std::pair<int, std::function<void(const wire::CallState &)> > > subscribers =
				_callSubscribers;
			for (size_t i = 0; i < subscribers.size(); ++i)
			{
				subscribers[i].second(call);
			}
			break;
		}
	case wire::Type::SyncState:
		wire::decode(frame.body, _sync);
		++_syncFrames;
		Notify();
		break;
	case wire::Type::TileState:
		{
			wire::TileState tile;
			wire::decode(frame.body, tile);
			for (size_t i = 0; i < _tileSubscribers.size(); ++i)
			{
				_tileSubscribers[i].second(tile);
			}
			break;
		}
	default:
		break;  // unknown frame types are ignored (Sup's rule)
	}
}

void ControlClient::Notify()
{
	// A copy: a subscriber may unsubscribe (or subscribe) from inside.
	std::vector<std::pair<int, std::function<void()> > > subscribers = _subscribers;
	for (size_t i = 0; i < subscribers.size(); ++i)
	{
		subscribers[i].second();
	}
}
