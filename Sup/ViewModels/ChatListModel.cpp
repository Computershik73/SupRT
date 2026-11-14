//
// ChatListModel.cpp
//

#include "pch.h"
#include "ViewModels\ChatListModel.h"
#include "Data\chattime.h"
#include "Data\queries.h"
#include "Data\rows.h"
#include "Data\utf.h"
#include "Controls\Motion.h"
#include "Services\Format.h"

using namespace Sup::ViewModels;
using namespace sup::data;

using namespace Platform;
using namespace Platform::Collections;
using namespace Windows::Foundation;
using namespace Windows::Foundation::Collections;
using namespace Windows::UI::Xaml;

namespace
{
	const int64_t kHalfHourMs = 30 * 60 * 1000;

	String^ Str(const std::string &utf8)
	{
		const std::wstring s = utf16(utf8);
		return ref new String(s.c_str(), static_cast<unsigned>(s.size()));
	}
}

ChatListModel::ChatListModel(Sup::Services::ControlClient &client, Sup::Services::Localizer &localizer, Reader &reader)
	: _client(client), _localizer(localizer), _reader(reader), _job(newJobToken()), _nextSubscription(0)
{
	const ChatPart kinds[] = {ChatPart::Main, ChatPart::Pinned, ChatPart::Archived};
	for (int p = 0; p < 3; ++p)
	{
		_parts[p].kind = kinds[p];
		_parts[p].items = ref new Vector<Object^>();
	}
}

void ChatListModel::Start()
{
	// The model lives as long as the process (AppHost): raw `this` is safe in
	// these subscriptions and in the Reader's continuations.
	_client.SubscribeChanged([this](int64_t seq, const std::vector<int64_t> &chats)
	{
		_gate.onChanged(seq, chats);
		Pump();
	});
	// The core ready (it may have just created sup.db) or its connection
	// moved: catch up - a query that finds nothing new costs little.
	_client.Subscribe([this]()
	{
		if (_client.IsReady())
		{
			Nudge();
		}
	});
	_localizer.Subscribe([this]() { RefreshTexts(); });
	_client.SubscribePresence([this](const sup::wire::Presence &p) { OnPresence(p); });
	ArmTimer();
	Pump();
}

void ChatListModel::Resume()
{
	RefreshTexts();
	ArmTimer();
	Nudge();
}

ChatItem^ ChatListModel::Find(String^ jid) const
{
	for (int p = 0; p < 3; ++p)
	{
		for (unsigned i = 0; i < _parts[p].items->Size; ++i)
		{
			ChatItem^ item = safe_cast<ChatItem^>(_parts[p].items->GetAt(i));
			if (item->Jid == jid)
			{
				return item;
			}
		}
	}
	return nullptr;
}

std::vector<Object^> ChatListModel::Listed() const
{
	std::vector<Object^> out;
	for (int p = 1; p >= 0; --p)
	{
		for (unsigned i = 0; i < _parts[p].items->Size; ++i)
		{
			out.push_back(_parts[p].items->GetAt(i));
		}
	}
	return out;
}

int ChatListModel::UnreadChats() const
{
	int count = 0;
	for (int p = 0; p < 2; ++p)
	{
		for (size_t i = 0; i < _parts[p].rows.size(); ++i)
		{
			if (_parts[p].rows[i].unread != 0)
			{
				++count;
			}
		}
	}
	return count;
}

int ChatListModel::Subscribe(std::function<void()> fn)
{
	_subscribers.push_back(std::make_pair(++_nextSubscription, fn));
	return _nextSubscription;
}

void ChatListModel::Unsubscribe(int id)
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

void ChatListModel::RequestAvatar(const std::string &jid)
{
	if (!_client.IsReady() || !_avatarAsked.insert(jid).second)
	{
		return;
	}
	_client.FetchAvatar(jid);
}

void ChatListModel::Nudge()
{
	_gate.onChanged(_gate.seq() + 1, std::vector<int64_t>());
	Pump();
}

void ChatListModel::Pump()
{
	RefreshRequest q;
	if (!_gate.take(&q))
	{
		return;
	}
	ChatListModel *self = this;
	_reader.run(_job, [self, q](sqlite3 *db) -> std::function<void()>
	{
		// The Reader's thread: SQL only; the answer goes back by value.
		ChatsResult r;
		std::string error;
		if (!readChats(db, q.since, q.hints, &r, &error))
		{
			OutputDebugStringA(("ChatListModel: " + error + "\n").c_str());
			return std::function<void()>();
		}
		return [self, r]() { self->Apply(r); };
	}, [self]()
	{
		self->_gate.failed();  // no sup.db yet: the next Changed or State asks again
	});
}

ChatItem^ ChatListModel::ItemOf(const Part &part, int64_t id)
{
	ChatItem^ item = ref new ChatItem();
	for (size_t i = 0; i < part.rows.size(); ++i)
	{
		if (part.rows[i].id == id)
		{
			item->Fill(part.rows[i]);
			break;
		}
	}
	return item;
}

bool ChatListModel::ApplyPart(Part &part, const ChatsResult &r, bool replace)
{
	if (replace)
	{
		part.rows = listedSorted(r.rows, part.kind);
		std::vector<Object^> items;
		items.reserve(part.rows.size());
		for (size_t i = 0; i < part.rows.size(); ++i)
		{
			ChatItem^ item = ref new ChatItem();
			item->Fill(part.rows[i]);
			items.push_back(item);
		}
		// One Reset: the first load, or a new epoch whose ids mean nothing.
		if (items.empty())
		{
			part.items->Clear();
		}
		else
		{
			part.items->ReplaceAll(ArrayReference<Object^>(&items[0], static_cast<unsigned>(items.size())));
		}
		return true;
	}
	const std::vector<ListOp> ops = mergeChats(&part.rows, r, part.kind);
	for (size_t i = 0; i < ops.size(); ++i)
	{
		const ListOp &op = ops[i];
		switch (op.kind)
		{
		case ListOp::Insert:
			part.items->InsertAt(op.index, ItemOf(part, op.id));
			break;
		case ListOp::Remove:
			part.items->RemoveAt(op.index);
			break;
		case ListOp::Move:
			{
				Object^ item = part.items->GetAt(op.index);
				part.items->RemoveAt(op.index);
				part.items->InsertAt(op.to, item);
				break;
			}
		case ListOp::Update:
			{
				ChatItem^ item = safe_cast<ChatItem^>(part.items->GetAt(op.index));
				for (size_t k = 0; k < part.rows.size(); ++k)
				{
					if (part.rows[k].id == op.id)
					{
						item->Fill(part.rows[k]);
						break;
					}
				}
				break;
			}
		}
	}
	return !ops.empty();
}

void ChatListModel::Apply(const ChatsResult &r)
{
	switch (_gate.finished(r))
	{
	case RefreshGate::Replace:
		for (int p = 0; p < 3; ++p)
		{
			ApplyPart(_parts[p], r, true);
		}
		Notify();
		break;
	case RefreshGate::Merge:
		{
			// The banner's news: the rows and the tiles before the merge (the archive stays quiet).
			std::vector<ChatRow> listed = _parts[0].rows;
			listed.insert(listed.end(), _parts[1].rows.begin(), _parts[1].rows.end());
			const std::vector<int64_t> news = newIncoming(listed, r.rows, Services::Format::NowMs());
			bool changed = false;
			for (int p = 0; p < 3; ++p)
			{
				changed = ApplyPart(_parts[p], r, false) || changed;
			}
			if (changed)
			{
				Notify();
			}
			for (size_t i = 0; i < news.size() && Incoming; ++i)
			{
				for (int p = 0; p < 2; ++p)
				{
					for (unsigned k = 0; k < _parts[p].items->Size; ++k)
					{
						ChatItem^ item = safe_cast<ChatItem^>(_parts[p].items->GetAt(k));
						if (item->Id() == news[i])
						{
							Incoming(item);
						}
					}
				}
			}
			break;
		}
	case RefreshGate::Discard:
		break;
	}
	Pump();  // what came in meanwhile
}

void ChatListModel::RefreshTexts()
{
	for (int p = 0; p < 3; ++p)
	{
		for (unsigned i = 0; i < _parts[p].items->Size; ++i)
		{
			safe_cast<ChatItem^>(_parts[p].items->GetAt(i))->Refresh();
		}
	}
}

void ChatListModel::ArmTimer()
{
	// Next local midnight, or half an hour: "12:34" turns into "Mon" at
	// midnight, and a time 10 hours old may turn at any hour.
	const int64_t wait = (std::min)(untilNextLocalDay(Sup::Services::Format::NowMs(), Sup::Services::Format::UtcOffsetMs()),
		kHalfHourMs) + 1000;
	if (_timer == nullptr)
	{
		_timer = ref new DispatcherTimer();
		ChatListModel *self = this;
		_timer->Tick += ref new EventHandler<Object^>([self](Object^, Object^)
		{
			self->RefreshTexts();
			self->ArmTimer();
		});
	}
	_timer->Stop();
	TimeSpan interval;
	interval.Duration = wait * 10000;
	_timer->Interval = interval;
	_timer->Start();
}

void ChatListModel::OnPresence(const sup::wire::Presence &p)
{
	if (!_typing.onPresence(p.jid, p.participant, p.state, Services::Format::NowMs()))
	{
		return;
	}
	ShowTyping(p.jid);
	if (_typingTimer == nullptr)
	{
		_typingTimer = ref new DispatcherTimer();
		_typingTimer->Interval = Sup::Controls::Motion::Seconds(5);
		ChatListModel *self = this;
		_typingTimer->Tick += ref new EventHandler<Object^>([self](Object^, Object^) { self->ExpireTyping(); });
	}
	if (_typing.empty())
	{
		_typingTimer->Stop();
	}
	else
	{
		_typingTimer->Start();
	}
}

void ChatListModel::ExpireTyping()
{
	const std::vector<std::string> gone = _typing.expire(Services::Format::NowMs());
	for (size_t i = 0; i < gone.size(); ++i)
	{
		ShowTyping(gone[i]);
	}
	if (_typing.empty())
	{
		_typingTimer->Stop();
	}
}

void ChatListModel::ShowTyping(const std::string &jid)
{
	ChatItem^ item = Find(Str(jid));
	if (item == nullptr)
	{
		return;
	}
	// ChatPage::OnPresence's words: "typing..." / "recording audio...", in a
	// group "<name> is typing..." with the participant.
	TypingState s;
	String^ text = nullptr;
	if (_typing.stateOf(jid, Services::Format::NowMs(), &s))
	{
		if (item->IsGroup && !s.participant.empty())
		{
			text = _localizer.Format(s.recording ? L"UserIsRecording" : L"UserIsTyping", Str(phoneTitle(s.participant)));
		}
		else
		{
			text = _localizer.Get(s.recording ? L"ComposingAudio" : L"Typing");
		}
	}
	item->SetTyping(text);
}

void ChatListModel::Notify()
{
	// A copy: a subscriber may unsubscribe (or subscribe) from inside.
	std::vector<std::pair<int, std::function<void()> > > subscribers = _subscribers;
	for (size_t i = 0; i < subscribers.size(); ++i)
	{
		subscribers[i].second();
	}
}
